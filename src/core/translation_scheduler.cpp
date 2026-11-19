#include "companion/translation.hpp"
#include <algorithm>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace companion {
namespace {
using Clock = std::chrono::steady_clock;
Clock::time_point saturated_after(Clock::time_point start, std::chrono::milliseconds interval) {
    const auto delta = std::chrono::duration_cast<Clock::duration>(interval);
    if (start.time_since_epoch() > Clock::duration::max() - delta) {
        return Clock::time_point::max();
    }
    return start + delta;
}
std::chrono::milliseconds sample_age(Clock::time_point acquired, Clock::time_point now) {
    if (now <= acquired) { return {}; }
    if constexpr (std::ratio_less_equal_v<Clock::period, std::milli>) {
        const auto start = acquired.time_since_epoch(), end = now.time_since_epoch();
        if (start >= Clock::duration::zero() || end <= Clock::duration::max() + start) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(now - acquired);
        }
    }
    // Subtract only after conversion to a floating duration: two valid signed
    // clock ticks can span more than duration::max(). Clamp metadata as well.
    using Milliseconds = std::chrono::duration<long double, std::milli>;
    const auto age = Milliseconds(now.time_since_epoch()).count() -
        Milliseconds(acquired.time_since_epoch()).count();
    const auto maximum = std::chrono::milliseconds::max();
    if (age >= static_cast<long double>(maximum.count())) { return maximum; }
    return std::chrono::milliseconds(static_cast<std::chrono::milliseconds::rep>(age));
}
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
    // The worker accepts only newline/tab controls; anything else, including
    // DEL, is a typed invalid input rather than a silent text mutation.
    for (const auto c : text) {
        const auto value = static_cast<unsigned char>(c);
        if ((value < 0x20 && value != '\n' && value != '\t') || value == 0x7f) { return false; }
    }
    return true;
}
std::size_t context_bytes(const std::vector<TranslationContextItem>& context) {
    std::size_t bytes = 0;
    for (const auto& item : context) { bytes += item.sample_id.size() + item.source_text.size(); }
    return bytes;
}
std::size_t input_bytes(const TranslationInput& input) {
    return input.source_text.size() + input.sample_id.size() + input.scene_id.size() + context_bytes(input.context);
}
}

struct TranslationScheduler::State {
    struct HistoryEntry {
        std::string sample_id, source_text;
    };
    // Equivalence scope: exact approved source, context, admission, scene and
    // provider/configuration identity. Observation sequence and acquisition
    // time are deliberately excluded so an identical observation that only
    // refreshes age is served without a second billable request. Revision is
    // included: a result from a prior source revision is never revived.
    struct Key {
        std::uint64_t session{}, region_generation{}, ocr_epoch{}, source_revision{}, scene{};
        std::size_t region_index{};
        TranslationAdmission admission{};
        std::string source_text, scene_id, provider_identity;
        std::vector<TranslationContextItem> context;
        bool operator==(const Key&) const = default;
    };
    const std::thread::id owner = std::this_thread::get_id();
    TranslationSchedulerOptions options;
    ProviderFactory factory;
    mutable std::mutex mutex;
    std::condition_variable changed;
    TranslationRegionState view;
    std::optional<std::pair<std::uint64_t, std::uint64_t>> latest; // (sequence, revision)
    std::optional<TranslationInput> pending;
    std::optional<TranslationIdentity> active;
    std::stop_source active_stop;
    std::optional<TranslationResult> mailbox;
    std::vector<HistoryEntry> history;
    std::uint64_t scene = 1;
    std::optional<Key> retained_key;
    std::optional<TranslationResult> retained_result;
    std::optional<std::string> previous_success;
    TranslationAdmission latest_admission = TranslationAdmission::confirmed_source;
    std::uint64_t discarded = 0, hits = 0;
    std::size_t in_flight_bytes = 0;
    std::uint64_t session = 0, generation = 0;
    bool configured = false, stopping = false, finished = false, cleared = false;
    std::thread worker;

    State(ProviderFactory f, TranslationSchedulerOptions o) : options(std::move(o)), factory(std::move(f)) {}
    void check_owner() const {
        if (std::this_thread::get_id() != owner) { throw std::logic_error("Translation controls require owner thread"); }
    }
    Key key_of(const TranslationInput& input) const {
        Key key;
        key.session = input.identity.session_id;
        key.region_generation = input.identity.region_generation;
        key.ocr_epoch = input.identity.ocr_epoch;
        key.source_revision = input.identity.source_revision;
        key.scene = scene;
        key.region_index = input.identity.region_index;
        key.admission = input.admission;
        key.source_text = input.source_text;
        key.scene_id = input.scene_id;
        key.provider_identity = options.provider_identity;
        key.context = input.context;
        return key;
    }
    // Stale identity: a newer submission, a trusted clear or a scene/session
    // invalidation gates delivery before display.
    bool current(const TranslationIdentity& id) const {
        return configured && !cleared && latest.has_value() &&
            std::make_pair(id.sequence_id, id.source_revision) == *latest &&
            id.session_id == session && id.region_generation == generation;
    }
    void stop_active() {
        if (active) { active_stop.request_stop(); }
    }
    void clear_retained() {
        retained_key.reset();
        retained_result.reset();
    }
    void cleared_view() {
        const auto epoch = view.identity.ocr_epoch;
        view = {};
        view.phase = TranslationPhase::cleared;
        if (latest) {
            view.identity = {session, generation, epoch, latest->first, latest->second, 0};
        } else {
            view.identity = {session, generation, epoch, 0, 0, 0};
        }
    }
    bool has_pending() const { return pending.has_value(); }
    void run() {
        std::unique_ptr<TranslationProvider> provider;
        try { provider = factory(); } catch (...) { /* Fixed unavailable status; no raw diagnostics. */ }
        for (;;) {
            TranslationInput input;
            std::stop_token token;
            Clock::time_point started;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return stopping || (!mailbox && has_pending()); });
                if (stopping) { break; }
                input = std::move(*pending);
                pending.reset();
                in_flight_bytes += input_bytes(input);
                active = input.identity;
                active_stop = std::stop_source{};
                token = active_stop.get_token();
                started = options.now();
            }
            TranslationResult result{input.identity, TranslationStatus::unavailable, {}};
            try {
                std::optional<TranslationResult> cached;
                {
                    std::lock_guard lock(mutex);
                    if (retained_key && retained_result && retained_result->status == TranslationStatus::success &&
                        key_of(input) == *retained_key) {
                        cached = *retained_result;
                        ++hits;
                    }
                }
                if (cached) {
                    // Rebound retained result: identical approved source and
                    // context, refreshed age, no second billable request.
                    result = *cached;
                    result.identity = input.identity;
                    result.acquired_at = input.acquired_at;
                    result.latency = std::chrono::duration_cast<std::chrono::milliseconds>(
                        options.now() - started);
                    result.from_cache = true;
                } else {
                    const auto deadline = saturated_after(started, options.timeout);
                    if (provider) { result = provider->translate(input, token, deadline); }
                    if (result.identity != input.identity) {
                        result = {input.identity, TranslationStatus::invalid_output, {}};
                    } else if (result.text_utf8.size() > options.max_translation_bytes) {
                        result = {input.identity, TranslationStatus::output_limit, {}};
                    } else if (result.status == TranslationStatus::success && !normalize_utf8(result.text_utf8)) {
                        result = {input.identity, TranslationStatus::invalid_output, {}};
                    }
                    if (result.status != TranslationStatus::success) { result.text_utf8.clear(); }
                    if (token.stop_requested()) { result = {input.identity, TranslationStatus::cancelled, {}}; }
                    if (result.status == TranslationStatus::success) {
                        std::lock_guard lock(mutex);
                        retained_key = key_of(input);
                        retained_result = result;
                    }
                }
            } catch (const std::bad_alloc&) { result = {input.identity, TranslationStatus::resource_limit, {}}; }
            catch (...) { result = {input.identity, TranslationStatus::process_failure, {}}; }
            result.acquired_at = input.acquired_at;
            {
                std::lock_guard lock(mutex);
                active.reset();
                in_flight_bytes -= input_bytes(input);
                if (!stopping) { mailbox = std::move(result); }
            }
            changed.notify_all();
        }
        provider.reset(); // Worker-owned destruction, including bounded cleanup.
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        changed.notify_all();
    }
};

TranslationScheduler::TranslationScheduler(ProviderFactory factory, TranslationSchedulerOptions options) {
    if (!factory || options.timeout.count() <= 0 || options.timeout > std::chrono::hours(24) ||
        options.max_admission_age.count() <= 0 || options.max_admission_age > std::chrono::hours(24) ||
        options.display_ttl.count() <= 0 || options.display_ttl > std::chrono::hours(24) ||
        options.max_source_bytes == 0 || options.max_source_bytes > 64 * 1024 ||
        options.max_translation_bytes == 0 || options.max_translation_bytes > 64 * 1024 ||
        options.max_context_entries == 0 || options.max_context_entries > 8 ||
        options.automatic_min_source_bytes > options.max_source_bytes || !options.now) {
        throw std::invalid_argument("Invalid translation scheduler options");
    }
    state_ = std::make_unique<State>(std::move(factory), std::move(options));
    state_->worker = std::thread([state = state_.get()] { state->run(); });
}
TranslationScheduler::~TranslationScheduler() {
    {
        std::lock_guard lock(state_->mutex);
        state_->stopping = true;
        state_->pending.reset();
        state_->stop_active();
    }
    state_->changed.notify_all();
    state_->worker.join();
}
void TranslationScheduler::configure(std::uint64_t session_id, std::uint64_t region_generation) {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    if (s.stopping) { throw std::logic_error("Translation scheduler is stopping"); }
    // Any configure call is a selection/session change: reset every retained
    // scope so no history, result or completion crosses the boundary.
    s.history.clear();
    s.clear_retained();
    s.pending.reset();
    s.stop_active();
    s.session = session_id;
    s.generation = region_generation;
    s.scene = 1;
    s.latest.reset();
    s.previous_success.reset();
    s.cleared = false;
    s.configured = true;
    s.view = {};
    s.view.identity = {session_id, region_generation, 0, 0, 0, 0};
    s.changed.notify_all();
}
void TranslationScheduler::advance_scene() {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    if (s.stopping || !s.configured) { return; }
    ++s.scene;
    s.history.clear();
    s.clear_retained();
    s.previous_success.reset();
    s.pending.reset();
    s.stop_active();
    s.cleared = true;
    s.cleared_view();
    s.changed.notify_all();
}
void TranslationScheduler::clear_region() {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    if (s.stopping || !s.configured) { return; }
    // Trusted clear: the current Turkish and its retained result never
    // redisplay; confirmed history survives for the continuing scene.
    s.clear_retained();
    s.previous_success.reset();
    s.pending.reset();
    s.stop_active();
    s.cleared = true;
    s.cleared_view();
    s.changed.notify_all();
}
bool TranslationScheduler::submit(TranslationObservation value) {
    auto& s = *state_; s.check_owner();
    std::string text = value.source_text;
    if (!normalize_utf8(text) || text.empty() || text.size() > s.options.max_source_bytes) {
        std::lock_guard lock(s.mutex);
        // Confirmed rejections are visible user actions; automatic ones are
        // silent eligibility decisions and never touch the display.
        if (value.admission == TranslationAdmission::confirmed_source && s.configured && !s.stopping) {
            s.view = {value.identity, TranslationPhase::terminal, TranslationStatus::invalid_input,
                {}, {}, {}, {}, false, false};
        }
        return false;
    }
    std::lock_guard lock(s.mutex);
    if (!s.configured || s.stopping) { return false; }
    if (value.identity.session_id != s.session || value.identity.region_generation != s.generation) { return false; }
    const auto order = std::make_pair(value.identity.sequence_id, value.identity.source_revision);
    if (s.latest && order < *s.latest) { return false; } // Older identity than the latest submit.
    if (value.admission == TranslationAdmission::automatic_opt_in) {
        // Documented eligibility policy: explicit opt-in, fresh observation
        // and a provisional-text floor. Automatically read text never enters
        // the confirmed-source context history.
        if (!s.options.automatic_admission_enabled) { return false; }
        const auto now = s.options.now();
        if (now < value.acquired_at || now > saturated_after(value.acquired_at, s.options.max_admission_age)) {
            return false;
        }
        if (s.options.automatic_min_source_bytes && text.size() < s.options.automatic_min_source_bytes) {
            return false;
        }
    }
    TranslationInput input;
    input.identity = value.identity;
    input.source_text = std::move(text);
    input.admission = value.admission;
    input.acquired_at = value.acquired_at;
    input.sample_id = "obs" + std::to_string(value.identity.sequence_id);
    input.scene_id = "scene" + std::to_string(s.scene);
    for (const auto& entry : s.history) {
        if (entry.sample_id == input.sample_id) { continue; } // Never the current source.
        input.context.push_back({entry.sample_id, entry.source_text});
    }
    // Repeated automatic observations can refresh an already visible result
    // without making it blink on every read. The complete cache key proves
    // equivalence, including context and revision. The old observation still
    // expires on schedule if the refreshed completion has not reached poll().
    const bool keep_visible = value.admission == TranslationAdmission::automatic_opt_in &&
        s.view.phase == TranslationPhase::terminal && s.view.status == TranslationStatus::success &&
        s.view.display_expires_at && s.options.now() < *s.view.display_expires_at &&
        s.retained_key && s.retained_result && !s.view.text_utf8.empty() &&
        s.view.text_utf8 == s.retained_result->text_utf8 && s.key_of(input) == *s.retained_key;
    if (value.admission == TranslationAdmission::confirmed_source) {
        // Enters the confirmed history only after this request's context is
        // fixed; a re-confirmation replaces its own earlier entry and
        // consecutive identical text does not duplicate an entry.
        std::erase_if(s.history, [&](const auto& entry) { return entry.sample_id == input.sample_id; });
        if (!s.history.empty() && s.history.back().source_text == input.source_text) {
            s.history.back() = {input.sample_id, input.source_text};
        } else {
            s.history.push_back({input.sample_id, input.source_text});
        }
        while (s.history.size() > s.options.max_context_entries) { s.history.erase(s.history.begin()); }
    }
    s.latest = order;
    s.latest_admission = value.admission;
    s.cleared = false; // A newly admitted submission reopens delivery.
    s.pending = std::move(input);
    if (s.active && std::make_pair(s.active->sequence_id, s.active->source_revision) < order) {
        // Bound the pending replacement: the superseded request is stopped.
        s.stop_active();
    }
    if (!keep_visible) {
        s.view = {};
        s.view.identity = value.identity;
        s.view.phase = TranslationPhase::pending;
    }
    s.changed.notify_all();
    return true;
}
std::optional<TranslationCompletion> TranslationScheduler::poll() {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    if (!s.mailbox) { return {}; }
    auto result = std::move(*s.mailbox);
    s.mailbox.reset();
    s.changed.notify_all();
    if (!s.current(result.identity)) {
        // Observable discard: a late reply for an older identity never
        // surfaces to the caller.
        ++s.discarded;
        return {};
    }
    const auto now = s.options.now();
    result.sample_age = sample_age(result.acquired_at, now);
    if (s.latest_admission == TranslationAdmission::automatic_opt_in &&
        now > saturated_after(result.acquired_at, s.options.max_admission_age)) {
        // The admission window closed before display; never fresh text.
        result.status = TranslationStatus::expired;
        result.text_utf8.clear();
    }
    bool text_changed = false;
    if (result.status == TranslationStatus::success) {
        // Compared against the last accepted success, matching the OCR
        // scheduler's text_changed semantics.
        text_changed = !s.previous_success || *s.previous_success != result.text_utf8;
        s.previous_success = result.text_utf8;
        s.view = {result.identity, TranslationPhase::terminal, result.status, result.text_utf8,
            result.acquired_at, result.sample_age, saturated_after(result.acquired_at, s.options.display_ttl),
            false, result.from_cache};
    } else {
        // A failure clears the displayed Turkish without locking the next
        // explicit confirmation.
        s.view = {result.identity, TranslationPhase::terminal, result.status, {},
            result.acquired_at, result.sample_age, {}, false, false};
    }
    return TranslationCompletion{std::move(result), text_changed};
}
bool TranslationScheduler::completion_ready() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.mailbox.has_value();
}
bool TranslationScheduler::has_work() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.active.has_value() || s.has_pending() || s.mailbox.has_value();
}
TranslationRegionState TranslationScheduler::region_state() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    auto view = s.view;
    view.work_pending = s.has_pending() || s.active.has_value() || s.mailbox.has_value();
    const auto now = s.options.now();
    if (view.acquired_at) { view.sample_age = sample_age(*view.acquired_at, now); }
    if (view.display_expires_at && now >= *view.display_expires_at) {
        view.status = TranslationStatus::expired;
        view.text_utf8.clear();
    }
    return view;
}
std::uint64_t TranslationScheduler::discarded_completions() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.discarded;
}
std::uint64_t TranslationScheduler::equivalence_hits() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.hits;
}
std::size_t TranslationScheduler::confirmed_history_size() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.history.size();
}
std::size_t TranslationScheduler::retained_bytes() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    std::size_t bytes = s.in_flight_bytes;
    if (s.pending) { bytes += input_bytes(*s.pending); }
    if (s.retained_result) {
        bytes += s.retained_result->text_utf8.size() + s.retained_result->model_type_used.size() +
            s.retained_result->model_type_requested.size();
        if (s.retained_key) { bytes += s.retained_key->source_text.size() + context_bytes(s.retained_key->context); }
    }
    for (const auto& entry : s.history) { bytes += entry.sample_id.size() + entry.source_text.size(); }
    return bytes;
}
void TranslationScheduler::request_shutdown() {
    auto& s = *state_; s.check_owner();
    {
        std::lock_guard lock(s.mutex);
        if (s.stopping) { return; }
        s.pending.reset();
        s.history.clear();
        s.clear_retained();
        s.previous_success.reset();
        s.mailbox.reset();
        s.stop_active();
        s.stopping = true;
        s.cleared = true;
    }
    s.changed.notify_all();
}
bool TranslationScheduler::shutdown_complete() const {
    auto& s = *state_; s.check_owner();
    std::lock_guard lock(s.mutex);
    return s.finished;
}
}
