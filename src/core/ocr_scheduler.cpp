#include "companion/ocr.hpp"
#include <array>
#include <atomic>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace companion {
struct GrayImage::Ledger {
    std::atomic<std::size_t> bytes{0};
    bool reserve(std::size_t size) {
        auto current = bytes.load();
        do {
            if (size > OcrSchedulerOptions::image_budget - current) { return false; }
        } while (!bytes.compare_exchange_weak(current, current + size));
        return true;
    }
};
GrayImage::GrayImage(std::shared_ptr<Ledger> ledger, std::size_t size)
    : ledger_(std::move(ledger)), pixels_(size) {}
GrayImage::~GrayImage() {
    const auto size = pixels_.size();
    // Release the allocation before making its reservation available to the
    // owner thread; decrementing first would permit a transient budget overrun.
    std::vector<std::uint8_t>().swap(pixels_);
    ledger_->bytes.fetch_sub(size);
}

namespace {
bool ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}
bool normalize_utf8(std::string& text) {
    // Reject overlong sequences, surrogates, truncated sequences and > U+10FFFF.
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
    std::size_t write = 0;
    for (std::size_t read = 0; read < text.size(); ++read) {
        if (text[read] == '\r') {
            text[write++] = '\n';
            if (read + 1 < text.size() && text[read + 1] == '\n') { ++read; }
        } else { text[write++] = text[read]; }
    }
    text.resize(write);
    std::size_t begin = 0, end = text.size();
    while (begin < end && ascii_space(static_cast<unsigned char>(text[begin]))) { ++begin; }
    while (end > begin && ascii_space(static_cast<unsigned char>(text[end - 1]))) { --end; }
    text.erase(end);
    text.erase(0, begin);
    return true;
}
}

struct OcrScheduler::State {
    struct Region {
        OcrRegionState view;
        std::optional<std::uint64_t> latest;
        std::optional<OcrInput> pending;
        std::optional<std::string> previous_success;
    };
    const std::thread::id owner = std::this_thread::get_id();
    OcrSchedulerOptions options;
    ProviderFactory factory;
    std::shared_ptr<GrayImage::Ledger> ledger = std::make_shared<GrayImage::Ledger>();
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::array<Region, 3> regions;
    std::size_t count = 0, cursor = 0;
    std::uint64_t session = 0, generation = 0, epoch = 0;
    bool configured = false, stopping = false, finished = false;
    std::optional<OcrIdentity> active;
    std::stop_source active_stop;
    std::optional<OcrResult> mailbox;
    std::thread worker;

    State(ProviderFactory f, OcrSchedulerOptions o) : options(std::move(o)), factory(std::move(f)) {}
    void check_owner() const {
        if (std::this_thread::get_id() != owner) { throw std::logic_error("OCR controls require owner thread"); }
    }
    void invalidate() {
        if (epoch == std::numeric_limits<std::uint64_t>::max()) { throw std::overflow_error("OCR epoch exhausted"); }
        ++epoch;
        configured = false;
        count = 0;
        for (auto& region : regions) { region = {}; }
        if (active) { active_stop.request_stop(); }
        // Retain a posted completion until poll: it still prevents redispatch.
    }
    bool has_pending() const {
        for (std::size_t i = 0; i < count; ++i) { if (regions[i].pending) { return true; } }
        return false;
    }
    bool current(const OcrIdentity& id) const {
        return configured && id.session_id == session && id.generation == generation && id.ocr_epoch == epoch &&
            id.region_index < count && regions[id.region_index].latest == id.sequence_id;
    }
    void run() {
        std::unique_ptr<OcrProvider> provider;
        try { provider = factory(); } catch (...) { /* Fixed unavailable status; no raw diagnostics. */ }
        for (;;) {
            OcrInput input;
            std::stop_token token;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return stopping || (!mailbox && has_pending()); });
                if (stopping) { break; }
                for (std::size_t offset = 0; offset < count; ++offset) {
                    const auto index = (cursor + offset) % count;
                    if (!regions[index].pending) { continue; }
                    input = std::move(*regions[index].pending);
                    regions[index].pending.reset();
                    cursor = (index + 1) % count;
                    break;
                }
                active = input.identity;
                active_stop = std::stop_source{};
                token = active_stop.get_token();
            }
            OcrResult result{input.identity, OcrStatus::unavailable, {}};
            try {
                if (provider) { result = provider->recognize(input, token, std::chrono::steady_clock::now() + options.timeout); }
                if (result.identity != input.identity) {
                    result = {input.identity, OcrStatus::invalid_output, {}};
                } else if (result.text_utf8.size() > options.max_text_bytes) {
                    result = {input.identity, OcrStatus::output_limit, {}};
                } else if (result.status == OcrStatus::success && !normalize_utf8(result.text_utf8)) {
                    result = {input.identity, OcrStatus::invalid_output, {}};
                }
                if (result.status != OcrStatus::success) { result.text_utf8.clear(); }
                if (token.stop_requested()) { result = {input.identity, OcrStatus::cancelled, {}}; }
            } catch (const std::bad_alloc&) { result = {input.identity, OcrStatus::resource_limit, {}}; }
            catch (...) { result = {input.identity, OcrStatus::process_failure, {}}; }
            // Release images before publishing; results never own image storage.
            input.image.reset();
            {
                std::lock_guard lock(mutex);
                active.reset();
                if (!stopping) { mailbox = std::move(result); }
            }
        }
        provider.reset(); // Worker-owned destruction, including bounded cleanup.
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        changed.notify_all();
    }
};

OcrScheduler::OcrScheduler(ProviderFactory factory, OcrSchedulerOptions options) {
    if (!factory || options.timeout.count() <= 0 || options.timeout > std::chrono::hours(24) ||
        options.max_text_bytes == 0 || options.max_text_bytes > 64 * 1024) {
        throw std::invalid_argument("Invalid OCR scheduler options");
    }
    state_ = std::make_unique<State>(std::move(factory), std::move(options));
    state_->worker = std::thread([state = state_.get()] { state->run(); });
}
OcrScheduler::~OcrScheduler() {
    {
        std::lock_guard lock(state_->mutex);
        state_->stopping = true;
        for (auto& region : state_->regions) { region.pending.reset(); }
        state_->active_stop.request_stop();
    }
    state_->changed.notify_all();
    state_->worker.join();
}
void OcrScheduler::configure(std::uint64_t session, std::uint64_t generation, std::size_t count) {
    auto& s = *state_; s.check_owner();
    if (count > s.regions.size()) { throw std::invalid_argument("At most three OCR regions"); }
    std::lock_guard lock(s.mutex);
    if (s.stopping) { throw std::logic_error("OCR scheduler is stopping"); }
    s.invalidate();
    s.session = session; s.generation = generation; s.count = count; s.cursor = 0; s.configured = true;
    for (std::size_t i = 0; i < count; ++i) { s.regions[i].view.identity = {session, generation, s.epoch, 0, i}; }
}
void OcrScheduler::reset() {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    s.invalidate();
}
void OcrScheduler::submit(std::vector<RegionUpdate>&& batch) {
    // Moving first ensures consumed frames are released even if validation throws.
    auto owned = std::move(batch);
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    if (!s.configured || s.stopping) { return; }
    std::array<const RegionUpdate*, 3> admitted{};
    for (const auto& update : owned) {
        if (update.generation != s.generation) { continue; }
        if (update.region_index >= s.count || !update.crop) { throw std::invalid_argument("Invalid OCR batch"); }
        const auto& metadata = update.crop->metadata();
        if (metadata.session_id != s.session) { continue; }
        if (admitted[update.region_index]) { throw std::invalid_argument("Duplicate OCR region in batch"); }
        const auto& region = s.regions[update.region_index];
        if (region.latest && metadata.sequence_id <= *region.latest) { continue; }
        admitted[update.region_index] = &update;
    }
    // Retire every superseded pending allocation before any replacement allocation.
    // All latest sequences advance under the same lock before worker dispatch.
    for (std::size_t i = 0; i < s.count; ++i) {
        if (!admitted[i]) { continue; }
        auto& region = s.regions[i];
        const auto sequence = admitted[i]->crop->metadata().sequence_id;
        region.latest = sequence;
        region.pending.reset();
        region.view = {{s.session, s.generation, s.epoch, sequence, i}, OcrPhase::pending, {}, {}};
        if (s.active && s.active->region_index == i) { s.active_stop.request_stop(); }
    }
    for (std::size_t i = 0; i < s.count; ++i) {
        if (!admitted[i]) { continue; }
        auto& region = s.regions[i];
        const auto& update = *admitted[i];
        const auto& m = update.crop->metadata();
        const auto failure = [&](OcrStatus status) { region.view.phase = OcrPhase::terminal; region.view.status = status; };
        if (update.source_bounds.width != m.width || update.source_bounds.height != m.height ||
            m.width > std::numeric_limits<std::size_t>::max() / m.height) {
            failure(OcrStatus::invalid_input); continue;
        }
        const auto size = m.width * m.height;
        if (!s.ledger->reserve(size)) { failure(OcrStatus::resource_limit); continue; }
        std::shared_ptr<GrayImage> image;
        bool constructed = false;
        try {
            if (s.options.before_image_allocation) { s.options.before_image_allocation(size); }
            // If shared_ptr control-block allocation fails it deletes the image,
            // whose destructor releases its reservation.
            auto* raw = new GrayImage(s.ledger, size);
            constructed = true;
            image.reset(raw);
        } catch (...) {
            if (!constructed) { s.ledger->bytes.fetch_sub(size); }
            failure(OcrStatus::resource_limit); continue;
        }
        const auto pixels = update.crop->pixels();
        for (std::size_t y = 0; y < m.height; ++y) {
            for (std::size_t x = 0; x < m.width; ++x) {
                const auto offset = y * m.stride + x * 4;
                const auto b = std::to_integer<unsigned>(pixels[offset]);
                const auto g = std::to_integer<unsigned>(pixels[offset + 1]);
                const auto r = std::to_integer<unsigned>(pixels[offset + 2]);
                // Rounded integer BT.601-style RGB luminance; alpha is ignored.
                image->pixels_[y * m.width + x] = static_cast<std::uint8_t>((77 * r + 150 * g + 29 * b + 128) >> 8);
            }
        }
        region.pending = OcrInput{region.view.identity, update.source_bounds, m.width, m.height, m.acquired_at, std::move(image)};
    }
    // Explicitly release the entire crop batch before notifying the worker.
    owned.clear();
    s.changed.notify_all();
}
std::optional<OcrCompletion> OcrScheduler::poll() {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    if (!s.mailbox) { return {}; }
    auto result = std::move(*s.mailbox);
    s.mailbox.reset();
    s.changed.notify_all();
    if (!s.current(result.identity) || s.stopping) { return {}; }
    auto& region = s.regions[result.identity.region_index];
    bool text_changed = false;
    if (result.status == OcrStatus::success) {
        text_changed = !region.previous_success || *region.previous_success != result.text_utf8;
        region.previous_success = result.text_utf8;
    }
    region.view = {result.identity, OcrPhase::terminal, result.status, result.text_utf8};
    return OcrCompletion{std::move(result), text_changed};
}
OcrRegionState OcrScheduler::region_state(std::size_t index) const {
    const auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    if (index >= s.count) { throw std::out_of_range("OCR region index"); }
    return s.regions[index].view;
}
bool OcrScheduler::completion_ready() const {
    const auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.mailbox.has_value();
}
std::size_t OcrScheduler::image_bytes_in_use() const { state_->check_owner(); return state_->ledger->bytes.load(); }
void OcrScheduler::request_shutdown() {
    auto& s = *state_; s.check_owner();
    {
        std::lock_guard lock(s.mutex);
        if (s.stopping) { return; }
        s.invalidate();
        s.stopping = true;
        s.mailbox.reset();
    }
    s.changed.notify_all();
}
bool OcrScheduler::shutdown_complete() const {
    const auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.finished;
}
}
