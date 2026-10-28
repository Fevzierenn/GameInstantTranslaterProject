#include "companion/subtitle_presentation.hpp"
#include <array>
#include <stdexcept>
#include <thread>
#include <utility>

namespace companion {
namespace {
using Clock = std::chrono::steady_clock;
Clock::time_point saturated_after(Clock::time_point start, std::chrono::milliseconds interval) {
    // Options limit interval to 24h, so the conversion itself is representable.
    const auto delta = std::chrono::duration_cast<Clock::duration>(interval);
    if (start.time_since_epoch() > Clock::duration::max() - delta) {
        return Clock::time_point::max();
    }
    return start + delta;
}
bool valid_utf8(const std::string& text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i++]);
        if (c <= 0x7f) { continue; }
        std::uint32_t value = 0, minimum = 0;
        unsigned remaining = 0;
        if (c >= 0xc2 && c <= 0xdf) { value = c & 0x1f; minimum = 0x80; remaining = 1; }
        else if (c >= 0xe0 && c <= 0xef) { value = c & 0x0f; minimum = 0x800; remaining = 2; }
        else if (c >= 0xf0 && c <= 0xf4) { value = c & 0x07; minimum = 0x10000; remaining = 3; }
        else { return false; }
        if (remaining > text.size() - i) { return false; }
        while (remaining-- != 0) {
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xc0) != 0x80) { return false; }
            value = (value << 6) | (next & 0x3f);
        }
        if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) { return false; }
    }
    return true;
}
}

struct SubtitlePresentation::State {
    struct Region {
        SubtitlePresentationState view;
        std::size_t empty_streak = 0;
        bool previous_nonempty_success = false;
    };
    SubtitlePresentationOptions options;
    const std::thread::id owner = std::this_thread::get_id();
    std::array<Region, 3> regions;
    std::uint64_t session{}, generation{}, epoch{};
    std::size_t count = 0;
    bool configured = false;
    explicit State(SubtitlePresentationOptions supplied) : options(std::move(supplied)) {}
    void check_owner() const {
        if (std::this_thread::get_id() != owner) { throw std::logic_error("Subtitle presentation owner thread required"); }
    }
    static void clear_display(Region& region, SubtitlePresentationPhase phase) {
        auto& view = region.view;
        std::string().swap(view.text_utf8);
        view.displayed_identity.reset();
        view.acquired_at.reset();
        view.display_expires_at.reset();
        view.consistency_count = 0;
        view.phase = phase;
        region.previous_nonempty_success = false;
    }
    static void expire(Region& region, Clock::time_point now) {
        if (region.view.display_expires_at && now >= *region.view.display_expires_at) {
            clear_display(region, SubtitlePresentationPhase::expired);
            region.empty_streak = 0;
        }
    }
};

SubtitlePresentation::SubtitlePresentation(SubtitlePresentationOptions options) {
    if (!options.now || options.display_ttl.count() <= 0 || options.display_ttl > std::chrono::hours(24) ||
        options.max_text_bytes == 0 || options.max_text_bytes > 64 * 1024) {
        throw std::invalid_argument("Invalid subtitle presentation options");
    }
    state_ = std::make_unique<State>(std::move(options));
}
SubtitlePresentation::~SubtitlePresentation() = default;
void SubtitlePresentation::configure(std::uint64_t session, std::uint64_t generation,
    std::uint64_t epoch, std::size_t count) {
    auto& s = *state_; s.check_owner();
    if (count > s.regions.size()) { throw std::invalid_argument("At most three subtitle regions"); }
    s.regions = {};
    s.session = session; s.generation = generation; s.epoch = epoch; s.count = count; s.configured = true;
}
void SubtitlePresentation::reset() {
    auto& s = *state_; s.check_owner();
    s.regions = {};
    s.configured = false;
}
bool SubtitlePresentation::consume(const OcrResult& observation) {
    auto& s = *state_; s.check_owner();
    const auto& id = observation.identity;
    if (!s.configured || id.session_id != s.session || id.generation != s.generation ||
        id.ocr_epoch != s.epoch || id.region_index >= s.count) { return false; }
    const auto now = s.options.now();
    auto& region = s.regions[id.region_index];
    State::expire(region, now);
    auto& view = region.view;
    if (observation.acquired_at > now || observation.sample_age.count() < 0 ||
        (view.latest_observation_identity && id.sequence_id <= view.latest_observation_identity->sequence_id) ||
        (view.latest_observation_acquired_at && observation.acquired_at <= *view.latest_observation_acquired_at) ||
        observation.text_utf8.size() > s.options.max_text_bytes ||
        (observation.status != OcrStatus::success && !observation.text_utf8.empty()) ||
        !valid_utf8(observation.text_utf8)) { return false; }

    view.latest_observation_identity = id;
    view.latest_observation_status = observation.status;
    view.latest_observation_acquired_at = observation.acquired_at;
    if (observation.status != OcrStatus::success) {
        region.empty_streak = 0;
        region.previous_nonempty_success = false;
        view.consistency_count = 0;
        if (!view.text_utf8.empty()) { view.phase = SubtitlePresentationPhase::provisional; }
        return true;
    }
    const auto expires_at = saturated_after(observation.acquired_at, s.options.display_ttl);
    if (now >= expires_at) {
        region.empty_streak = 0;
        region.previous_nonempty_success = false;
        view.consistency_count = 0;
        if (view.text_utf8.empty()) { view.phase = SubtitlePresentationPhase::expired; }
        else { view.phase = SubtitlePresentationPhase::provisional; }
        return true;
    }
    if (observation.text_utf8.empty()) {
        region.previous_nonempty_success = false;
        view.consistency_count = 0;
        if (region.empty_streak < 2) { ++region.empty_streak; }
        if (region.empty_streak == 2 || view.text_utf8.empty()) {
            State::clear_display(region, SubtitlePresentationPhase::empty);
        } else { view.phase = SubtitlePresentationPhase::provisional; }
        return true;
    }
    const bool agrees = region.previous_nonempty_success && view.text_utf8 == observation.text_utf8;
    view.text_utf8 = observation.text_utf8;
    view.displayed_identity = id;
    view.acquired_at = observation.acquired_at;
    view.display_expires_at = expires_at;
    view.consistency_count = agrees ? 2 : 1;
    view.phase = agrees ? SubtitlePresentationPhase::temporal_agreement : SubtitlePresentationPhase::provisional;
    region.empty_streak = 0;
    region.previous_nonempty_success = true;
    return true;
}
SubtitlePresentationState SubtitlePresentation::region_state(std::size_t index) const {
    auto& s = *state_; s.check_owner();
    if (index >= s.count) { throw std::out_of_range("Subtitle region index"); }
    State::expire(s.regions[index], s.options.now());
    return s.regions[index].view;
}
}
