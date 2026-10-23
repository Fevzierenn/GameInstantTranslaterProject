#include "companion/region_pipeline.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace companion {
namespace {
constexpr std::size_t crop_limit = 40 * 1024 * 1024;
constexpr std::size_t signature_limit = 64 * 1024 * 1024;
std::size_t multiply(std::size_t a, std::size_t b) {
    if (b && a > std::numeric_limits<std::size_t>::max() / b) {
        throw std::overflow_error("Region size overflow");
    }
    return a * b;
}
std::vector<std::byte> signature(const Frame& frame, PixelRegion bounds) {
    std::vector<std::byte> result(multiply(multiply(bounds.width, bounds.height), 3));
    auto out = result.begin();
    for (std::size_t y = 0; y < bounds.height; ++y) {
        auto offset = (bounds.y + y) * frame.metadata().stride + bounds.x * 4;
        for (std::size_t x = 0; x < bounds.width; ++x, offset += 4) {
            for (std::size_t c = 0; c < 3; ++c) { *out++ = frame.pixels()[offset + c]; }
        }
    }
    return result;
}
bool different(const std::vector<std::byte>& a, const std::vector<std::byte>& b,
               const ChangeSettings& settings) {
    if (b.empty()) { return true; }
    const auto count = a.size() / 3;
    const auto required = std::max<std::size_t>(1, static_cast<std::size_t>(
        std::ceil(static_cast<double>(count) * settings.changed_fraction)));
    std::size_t changed = 0;
    for (std::size_t p = 0; p < a.size(); p += 3) {
        bool differs = false;
        for (std::size_t c = 0; c < 3; ++c) {
            const auto delta = std::abs(std::to_integer<int>(a[p + c]) - std::to_integer<int>(b[p + c]));
            differs = differs || static_cast<unsigned>(delta) >= settings.channel_delta;
        }
        if (differs && ++changed >= required) { return true; }
    }
    return false;
}
}
FramePtr crop_frame(const Frame& frame, PixelRegion bounds) {
    const auto& source = frame.metadata();
    if (!bounds.width || !bounds.height || bounds.x > source.width || bounds.y > source.height ||
        bounds.width > source.width - bounds.x || bounds.height > source.height - bounds.y) {
        throw std::invalid_argument("Invalid crop bounds");
    }
    const auto stride = multiply(bounds.width, 4);
    std::vector<std::byte> pixels(multiply(stride, bounds.height));
    for (std::size_t y = 0; y < bounds.height; ++y) {
        const auto offset = (bounds.y + y) * source.stride + bounds.x * 4;
        std::copy_n(frame.pixels().begin() + offset, stride, pixels.begin() + y * stride);
    }
    auto metadata = source;
    metadata.width = bounds.width;
    metadata.height = bounds.height;
    metadata.stride = stride;
    return Frame::copy(metadata, pixels);
}
struct RegionPipeline::State {
    struct Observation {
        PixelRegion bounds;
        std::vector<std::byte> candidate, emitted;
        std::chrono::steady_clock::time_point started{};
        std::size_t count = 0;
    };
    struct Allocation { std::weak_ptr<const Frame> frame; std::size_t bytes; };
    ChangeSettings settings;
    bool configured = false;
    std::uint64_t generation = 0;
    std::uint64_t session = 0;
    std::size_t width = 0, height = 0;
    std::vector<Observation> observations;
    std::vector<Allocation> allocations;
    bool seen = false, sampled = false;
    std::uint64_t sequence = 0;
    std::chrono::steady_clock::time_point received{}, sample_time{};
};
RegionPipeline::RegionPipeline(ChangeSettings settings) : state_(std::make_unique<State>()) {
    if (settings.sample_interval.count() <= 0 || settings.stable_duration.count() <= 0 ||
        settings.max_observation_gap < settings.sample_interval || settings.minimum_observations < 2 ||
        settings.channel_delta < 1 || settings.channel_delta > 255 ||
        !std::isfinite(settings.changed_fraction) || settings.changed_fraction <= 0 || settings.changed_fraction > 1) {
        throw std::invalid_argument("Invalid change settings");
    }
    state_->settings = settings;
    state_->allocations.reserve(3);
}
RegionPipeline::~RegionPipeline() = default;
void RegionPipeline::configure(const RegionConfiguration& configuration) {
    if (!configuration.frame_width || !configuration.frame_height || configuration.frame_width > 4096 ||
        configuration.frame_height > 2304 || multiply(multiply(configuration.frame_width, configuration.frame_height), 4) > crop_limit) {
        throw std::invalid_argument("Frame exceeds processing limits");
    }
    Regions content;
    content.set(std::span(&configuration.content, 1));
    const auto area = content.map(configuration.frame_width, configuration.frame_height).front();
    Regions regions;
    regions.set(configuration.regions);
    auto mapped = regions.map(area.width, area.height);
    std::vector<State::Observation> observations;
    std::size_t crop_bytes = 0, signature_bytes = 0;
    for (auto bounds : mapped) {
        bounds.x += area.x;
        bounds.y += area.y;
        const auto pixels = multiply(bounds.width, bounds.height);
        const auto bytes = multiply(pixels, 4);
        const auto signatures = multiply(pixels, 6);
        if (bytes > crop_limit - crop_bytes || signatures > signature_limit - signature_bytes) {
            throw std::invalid_argument("Region storage exceeds processing limits");
        }
        crop_bytes += bytes;
        signature_bytes += signatures;
        observations.push_back({bounds, {}, {}, {}, 0});
    }
    if (state_->generation == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("Pipeline generation exhausted");
    }
    state_->observations = std::move(observations);
    state_->session = configuration.session_id;
    state_->width = configuration.frame_width;
    state_->height = configuration.frame_height;
    ++state_->generation;
    state_->configured = true;
    state_->seen = state_->sampled = false;
}
void RegionPipeline::reset() noexcept {
    state_->configured = false;
    state_->observations.clear();
    state_->seen = state_->sampled = false;
}
bool RegionPipeline::configured() const noexcept { return state_->configured; }
std::uint64_t RegionPipeline::generation() const noexcept { return state_->generation; }
std::vector<RegionUpdate> RegionPipeline::process(const Frame& frame) {
    auto& s = *state_;
    const auto& metadata = frame.metadata();
    if (!s.configured) { return {}; }
    if (metadata.session_id != s.session || metadata.width != s.width || metadata.height != s.height) {
        reset();
        return {};
    }
    if (metadata.stride > crop_limit / metadata.height) {
        throw std::invalid_argument("Frame storage exceeds processing limits");
    }
    if (s.seen && (metadata.sequence_id <= s.sequence || metadata.acquired_at < s.received)) { return {}; }
    s.seen = true;
    s.sequence = metadata.sequence_id;
    s.received = metadata.acquired_at;
    if (s.sampled && metadata.acquired_at - s.sample_time < s.settings.sample_interval) { return {}; }
    const bool gap = s.sampled && metadata.acquired_at - s.sample_time > s.settings.max_observation_gap;
    s.sampled = true;
    s.sample_time = metadata.acquired_at;
    std::vector<std::size_t> eligible;
    std::vector<std::vector<std::byte>> current;
    current.reserve(s.observations.size());
    for (std::size_t i = 0; i < s.observations.size(); ++i) {
        auto& observation = s.observations[i];
        current.push_back(signature(frame, observation.bounds));
        if (gap || !observation.count || different(current.back(), observation.candidate, s.settings)) {
            observation.candidate = current.back();
            observation.started = metadata.acquired_at;
            observation.count = 1;
        } else if (observation.count < s.settings.minimum_observations) {
            ++observation.count;
        }
        if (observation.count >= s.settings.minimum_observations &&
            metadata.acquired_at - observation.started >= s.settings.stable_duration &&
            different(current.back(), observation.emitted, s.settings)) { eligible.push_back(i); }
    }
    std::erase_if(s.allocations, [](const auto& allocation) { return allocation.frame.expired(); });
    std::size_t outstanding = 0, needed = 0;
    for (const auto& allocation : s.allocations) { outstanding += allocation.bytes; }
    for (auto i : eligible) { needed += current[i].size() / 3 * 4; }
    if (eligible.size() > 3 - s.allocations.size() || needed > crop_limit - outstanding) { return {}; }
    std::vector<RegionUpdate> result;
    result.reserve(eligible.size());
    for (auto i : eligible) {
        result.push_back({i, s.generation, s.observations[i].bounds, crop_frame(frame, s.observations[i].bounds)});
    }
    // No allocating operations remain: acknowledge the entire constructed batch atomically.
    for (std::size_t j = 0; j < eligible.size(); ++j) {
        const auto i = eligible[j];
        s.observations[i].emitted = std::move(current[i]);
        s.allocations.push_back({result[j].crop, result[j].crop->pixels().size()});
    }
    return result;
}
}
