#include "companion/ocr.hpp"
#include "companion/subtitle_preparation.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
using namespace companion;
namespace {
void check(bool value, const char* message) {
    if (!value) { throw std::runtime_error(message); }
}
template<class F> void rejects(F action) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Expected exception");
}
// Deadlines only guard broken tests; ordering always uses gates or observable
// scheduler state. No assertion depends on elapsed time or sleeps.
template<class F> void await(F predicate) {
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= limit) { throw std::runtime_error("Synchronization watchdog expired"); }
        std::this_thread::yield();
    }
}
FramePtr frame(std::uint64_t sequence, unsigned value = 0, std::size_t width = 4,
    std::size_t height = 2, std::uint64_t session = 7, int time = 0) {
    const auto stride = width * 4 + 8;
    std::vector<std::byte> pixels(stride * height, std::byte{222});
    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            for (std::size_t c = 0; c < 3; ++c) { pixels[y * stride + x * 4 + c] = std::byte(value); }
            pixels[y * stride + x * 4 + 3] = std::byte{255};
        }
    }
    return Frame::copy({session, sequence, std::chrono::steady_clock::time_point{} + std::chrono::milliseconds(time),
        width, height, stride, PixelFormat::bgra8, ColorSpace::srgb_sdr, {}}, pixels);
}
RegionUpdate update(std::uint64_t sequence, std::size_t region = 0, std::uint64_t generation = 11,
    std::uint64_t session = 7, std::size_t width = 4, std::size_t height = 2, int acquired_ms = 0) {
    return {region, generation, {3, 5, width, height}, frame(sequence, 42, width, height, session, acquired_ms)};
}
struct FakeClock {
    std::atomic<int> milliseconds{0};
    std::chrono::steady_clock::time_point now() const {
        return std::chrono::steady_clock::time_point{} + std::chrono::milliseconds(milliseconds.load());
    }
    OcrSchedulerOptions options() {
        OcrSchedulerOptions result;
        result.admission_policy = OcrAdmissionPolicy::subtitle_latest_pending;
        result.now = [this] { return now(); };
        return result;
    }
};
struct Call {
    OcrIdentity identity;
    PixelRegion bounds;
    std::vector<std::uint8_t> pixels;
    std::chrono::steady_clock::time_point deadline;
    bool stopped = false;
    std::size_t width{}, height{};
    std::optional<PixelRegion> prepared_bounds{};
};
struct Control {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<Call> calls;
    std::vector<OcrResult> replies;
    std::vector<std::shared_ptr<const GrayImage>> retained;
    std::size_t permits = 0;
    bool retain = false, stop_releases = false;
    std::thread::id constructed_on, destroyed_on;
    bool destroyed = false;

    void release(OcrStatus status = OcrStatus::success, std::string text = "A") {
        std::lock_guard lock(mutex);
        replies.push_back({{}, status, std::move(text)});
        ++permits;
        changed.notify_all();
    }
    std::size_t count() { std::lock_guard lock(mutex); return calls.size(); }
    Call call(std::size_t index) { std::lock_guard lock(mutex); return calls.at(index); }
    bool stopped(std::size_t index) { std::lock_guard lock(mutex); return calls.at(index).stopped; }
    void clear_retained() { std::lock_guard lock(mutex); retained.clear(); }
};
// Make assertion failures unwind safely even when a test deliberately keeps a
// provider blocked after cancellation to exercise a late completion.
struct Cleanup {
    std::shared_ptr<Control> control;
    ~Cleanup() {
        std::lock_guard lock(control->mutex);
        control->stop_releases = true;
        control->changed.notify_all();
    }
};
class GatedProvider final : public OcrProvider {
public:
    explicit GatedProvider(std::shared_ptr<Control> control) : control_(std::move(control)) {
        std::lock_guard lock(control_->mutex);
        control_->constructed_on = std::this_thread::get_id();
    }
    ~GatedProvider() override {
        std::lock_guard lock(control_->mutex);
        control_->destroyed_on = std::this_thread::get_id();
        control_->destroyed = true;
        control_->changed.notify_all();
    }
    OcrResult recognize(const OcrInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) override {
        auto& c = *control_;
        std::size_t index;
        {
            std::lock_guard lock(c.mutex);
            index = c.calls.size();
            c.calls.push_back({input.identity, input.source_bounds,
                {input.image->pixels().begin(), input.image->pixels().end()}, deadline, false,
                input.width, input.height, input.prepared_bounds});
            if (c.retain) { c.retained.push_back(input.image); }
            c.changed.notify_all();
        }
        // Scheduler invokes stop callbacks while holding its own mutex. This
        // callback never calls scheduler controls and only signals this gate.
        std::stop_callback callback(stop, [&] {
            std::lock_guard lock(c.mutex);
            c.calls[index].stopped = true;
            c.changed.notify_all();
        });
        std::unique_lock lock(c.mutex);
        c.changed.wait(lock, [&] { return c.permits != 0 || (c.stop_releases && c.calls[index].stopped); });
        if (c.permits == 0) { return {input.identity, OcrStatus::cancelled, {}}; }
        --c.permits;
        auto result = std::move(c.replies.front());
        c.replies.erase(c.replies.begin());
        result.identity = input.identity;
        // Deliberately forged provider metadata must never escape the scheduler.
        result.preparation_profile = OcrPreparationProfile::glyph_mask_v3;
        result.source_bounds = {9000, 9000, 9000, 9000};
        result.prepared_bounds = PixelRegion{9999, 9999, 9999, 9999};
        return result;
    }
private:
    std::shared_ptr<Control> control_;
};
OcrScheduler::ProviderFactory factory(std::shared_ptr<Control> control) {
    return [control] { return std::make_unique<GatedProvider>(control); };
}
OcrCompletion completion(OcrScheduler& scheduler) {
    await([&] { return scheduler.completion_ready(); });
    auto result = scheduler.poll();
    check(result.has_value(), "Expected current completion");
    return std::move(*result);
}
void shutdown(OcrScheduler& scheduler, const std::shared_ptr<Control>& control) {
    // Enable cooperative cancellation before requesting shutdown. Normal test
    // jobs remain deliberately blocked after stop to exercise late completion.
    { std::lock_guard lock(control->mutex); control->stop_releases = true; control->changed.notify_all(); }
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}
void lifecycle_and_conversion() {
    const auto owner = std::this_thread::get_id();
    auto c = std::make_shared<Control>();
    OcrScheduler scheduler(factory(c));
    Cleanup cleanup{c};
    scheduler.configure(7, 11, 1);
    auto source = frame(1);
    std::vector<std::byte> bytes(source->pixels().begin(), source->pixels().end());
    // Pure red/green/blue/white, repeated on padded rows; alpha ignored.
    const std::array<std::array<unsigned,3>,4> bgr{{{0,0,255},{0,255,0},{255,0,0},{255,255,255}}};
    for (std::size_t y = 0; y < 2; ++y) {
        for (std::size_t x = 0; x < 4; ++x) {
            for (std::size_t k = 0; k < 3; ++k) { bytes[y * source->metadata().stride + 4*x+k] = std::byte(bgr[x][k]); }
        }
    }
    auto crop = Frame::copy(source->metadata(), bytes);
    std::weak_ptr<const Frame> weak = crop;
    std::vector<RegionUpdate> batch{{0, 11, {3,5,4,2}, std::move(crop)}};
    scheduler.submit(std::move(batch));
    check(weak.expired(), "Submit releases pipeline crop before returning");
    await([&] { return c->count() == 1; });
    const auto call = c->call(0);
    check(call.pixels == std::vector<std::uint8_t>({77,149,29,255,77,149,29,255}), "Packed integer luminance respects stride");
    check(call.bounds.x == 3 && call.bounds.y == 5 && call.bounds.width == 4 &&
        call.identity.session_id == 7 && call.identity.sequence_id == 1, "Provider metadata");
    c->release();
    check(completion(scheduler).text_changed, "First accepted success changes text");
    check(scheduler.image_bytes_in_use() == 0, "Completed input allocation released");
    shutdown(scheduler, c);
    std::lock_guard lock(c->mutex);
    check(c->constructed_on != owner && c->constructed_on == c->destroyed_on && c->destroyed,
        "Provider construction/destruction belong to worker");
}
void latest_and_round_robin() {
    auto c = std::make_shared<Control>();
    OcrScheduler scheduler(factory(c)); scheduler.configure(7,11,3);
    Cleanup cleanup{c};
    scheduler.submit({update(1)});
    await([&] { return c->count() == 1; });
    scheduler.submit({update(2,0),update(2,1),update(2,2)});
    await([&] { return c->stopped(0); });
    scheduler.submit({update(3,0),update(3,1),update(3,2)});
    check(scheduler.image_bytes_in_use() == 32, "Only active plus three latest pending images retained");
    check(scheduler.region_state(0).phase == OcrPhase::pending && scheduler.region_state(0).text_utf8.empty(),
        "Replacement displays pending without obsolete text");
    c->release(OcrStatus::success,"obsolete");
    await([&] { return scheduler.completion_ready(); });
    check(c->count() == 1, "Mailbox blocks further dispatch until drained");
    check(!scheduler.poll(), "Late superseded completion rejected");
    for (std::size_t index = 1; index <= 3; ++index) {
        await([&] { return c->count() == index + 1; });
        const auto call = c->call(index);
        check(call.identity.region_index == index % 3 && call.identity.sequence_id == (index == 3 ? 5U : 3U),
            "All three regions served round-robin with latest sequence");
        // Keep region zero hot while one/two are serviced; it cannot jump ahead.
        if (index < 3) { scheduler.submit({update(index+3,0)}); }
        c->release();
        const auto result = completion(scheduler);
        check(result.result.identity.region_index == index % 3, "Fair completion order");
    }
    check(c->call(3).identity.sequence_id == 5, "Pending replacement retires intermediate region zero inputs");
    shutdown(scheduler,c);
}
void identity_and_posted_completion() {
    auto c = std::make_shared<Control>();
    OcrScheduler scheduler(factory(c)); scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    scheduler.submit({update(1)}); await([&] { return c->count() == 1; });
    const auto first_epoch = c->call(0).identity.ocr_epoch;
    c->release(OcrStatus::success,"posted old");
    await([&] { return scheduler.completion_ready(); });
    scheduler.reset(); scheduler.configure(7,11,1);
    check(scheduler.region_state(0).phase == OcrPhase::waiting && scheduler.region_state(0).text_utf8.empty(),
        "Reset clears display immediately");
    scheduler.submit({update(1)});
    check(!scheduler.poll(), "Completion posted before reset rejected by epoch");
    await([&] { return c->count() == 2; });
    check(c->call(1).identity.ocr_epoch > first_epoch, "Region reuse receives fresh epoch even with repeated sequence");
    scheduler.configure(8,12,1);
    await([&] { return c->stopped(1); });
    scheduler.submit({update(2,0,11,8),update(3,0,12,7)});
    check(scheduler.region_state(0).phase == OcrPhase::waiting, "Wrong generation/session input ignored");
    scheduler.submit({update(1,0,12,8)});
    c->release(OcrStatus::success,"late old"); await([&] { return scheduler.completion_ready(); });
    check(!scheduler.poll(), "Old session/generation completion rejected");
    await([&] { return c->count() == 3; });
    c->release(OcrStatus::success,"new");
    const auto accepted = completion(scheduler);
    check(accepted.result.identity.session_id == 8 && accepted.result.identity.generation == 12 && accepted.text_changed,
        "New session region reuse accepted with cleared dedup");
    scheduler.configure(8,13,1);
    scheduler.submit({update(1,0,13,8)}); await([&] { return c->count() == 4; });
    c->release(OcrStatus::success,"new"); check(completion(scheduler).text_changed, "Generation-only reset clears dedup");
    shutdown(scheduler,c);
}
void text_and_failures() {
    auto c = std::make_shared<Control>();
    OcrSchedulerOptions options; options.max_text_bytes = 32;
    OcrScheduler scheduler(factory(c),options); scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    std::size_t calls = 0;
    const auto run = [&](OcrStatus status, std::string text) {
        scheduler.submit({update(++calls)});
        await([&] { return c->count() == calls; });
        c->release(status,std::move(text));
        return completion(scheduler);
    };
    check(run(OcrStatus::success," \tA\r\nB\rC \v").result.text_utf8 == "A\nB\nC", "ASCII trim and CR normalization");
    check(!run(OcrStatus::success,"A\nB\nC").text_changed, "A/A dedup");
    check(run(OcrStatus::success,"B").text_changed && run(OcrStatus::success,"A\nB\nC").text_changed, "A/B/A all transitions");
    check(run(OcrStatus::success," \t\r\n").text_changed && scheduler.region_state(0).text_utf8.empty(), "Successful empty clears text");
    check(!run(OcrStatus::success,"").text_changed, "Repeated empty dedup");
    check(run(OcrStatus::success,"text").text_changed && run(OcrStatus::success,"").text_changed, "Empty/text/empty transitions");
    check(run(OcrStatus::success,"same").text_changed, "New success");
    const auto error = run(OcrStatus::timeout,"discard diagnostic");
    check(error.result.status == OcrStatus::timeout && error.result.text_utf8.empty() && !error.text_changed, "Error is explicit and never exposes diagnostic");
    check(!run(OcrStatus::success,"same").text_changed && scheduler.region_state(0).status == OcrStatus::success,
        "Error/same success recovers status without duplicate text event");
    const std::array<std::string,7> invalid{{std::string("\xc0\xaf",2),std::string("\xed\xa0\x80",3),
        std::string("\xf4\x90\x80\x80",4),std::string("\xe2\x82",2),std::string("\x80",1),
        std::string("\xe0\x80\x80",3),std::string("\xf0\x80\x80\x80",4)}};
    for (const auto& bytes : invalid) {
        const auto result = run(OcrStatus::success,bytes);
        check(result.result.status == OcrStatus::invalid_output && result.result.text_utf8.empty(), "Invalid UTF-8 rejected");
    }
    const auto unicode = std::string("\xc4\xb0\xc4\x9f \xf0\x9f\x98\x80",9);
    check(run(OcrStatus::success,unicode).result.text_utf8 == unicode, "Valid Unicode preserved without normalization");
    check(run(OcrStatus::success,std::string(33,'x')).result.status == OcrStatus::output_limit, "Output byte limit enforced");
    scheduler.submit({update(calls)});
    check(scheduler.region_state(0).status == OcrStatus::output_limit && c->count() == calls,
        "Identical stable sequence does not automatically retry failure");
    shutdown(scheduler,c);
}
void allocation_failure() {
    auto c = std::make_shared<Control>();
    bool fail = true;
    OcrSchedulerOptions options;
    options.before_image_allocation = [&](std::size_t) { if (fail) { throw std::bad_alloc(); } };
    OcrScheduler scheduler(factory(c),options); scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    auto crop = update(1); std::weak_ptr<const Frame> weak = crop.crop;
    std::vector<RegionUpdate> batch; batch.push_back(std::move(crop)); scheduler.submit(std::move(batch));
    check(weak.expired() && scheduler.image_bytes_in_use() == 0 &&
        scheduler.region_state(0).status == OcrStatus::resource_limit, "Allocation failure releases crop and ledger reservation");
    fail = false;
    scheduler.submit({update(1)});
    check(scheduler.region_state(0).status == OcrStatus::resource_limit, "Failed sequence is acknowledged without implicit retry");
    scheduler.submit({update(2)}); await([&] { return c->count() == 1; });
    c->release(); check(completion(scheduler).result.status == OcrStatus::success, "Next changed stable input recovers allocation failure");
    shutdown(scheduler,c);
}
void aggregate_budget_across_reset(bool subtitle = false) {
    auto c = std::make_shared<Control>(); c->retain = true;
    FakeClock clock;
    OcrScheduler scheduler(factory(c), subtitle ? clock.options() : OcrSchedulerOptions{}); scheduler.configure(7,11,3);
    Cleanup cleanup{c};
    constexpr std::size_t width = 2048, height = 2048, bytes = width*height;
    scheduler.submit({update(1,0,11,7,width,height)});
    await([&] { return c->count() == 1; });
    // Keep old active allocation charged while reset admits three replacements.
    scheduler.reset(); scheduler.configure(7,11,3);
    scheduler.submit({update(2,0,11,7,width,height),update(2,1,11,7,width,height),update(2,2,11,7,width,height)});
    check(scheduler.image_bytes_in_use() == 4*bytes, "Active allocation stays charged across reset");
    c->release(); await([&] { return scheduler.completion_ready(); }); check(!scheduler.poll(), "Old active result stale after reset");
    await([&] { return c->count() == 2; });
    c->release(); completion(scheduler);
    await([&] { return c->count() == 3; });
    c->release(); completion(scheduler);
    await([&] { return c->count() == 4; });
    c->release(); completion(scheduler);
    check(scheduler.image_bytes_in_use() == 4*bytes, "Provider-retained images remain ledger-accounted after completion");
    scheduler.reset(); scheduler.configure(7,11,3);
    scheduler.submit({update(3,0,11,7,width,height),update(3,1,11,7,width,height),update(3,2,11,7,width,height)});
    check(scheduler.image_bytes_in_use() == OcrSchedulerOptions::image_budget &&
        scheduler.region_state(1).status == OcrStatus::resource_limit && scheduler.region_state(2).status == OcrStatus::resource_limit,
        "Aggregate budget includes provider-retained allocations across reset");
    await([&] { return c->count() == 5; });
    c->clear_retained();
    check(scheduler.image_bytes_in_use() == bytes, "Final shared image owner releases original reservations");
    c->release(); completion(scheduler);
    check(scheduler.image_bytes_in_use() == 0, "All ledger bytes return after final owner release");
    shutdown(scheduler,c);
}
void subtitle_progress_and_fairness() {
    FakeClock clock;
    auto c = std::make_shared<Control>();
    OcrScheduler scheduler(factory(c), clock.options()); scheduler.configure(7,11,3);
    Cleanup cleanup{c};
    scheduler.submit({update(1)}); await([&] { return c->count() == 1; });
    scheduler.submit({update(2,0),update(2,1),update(2,2)});
    scheduler.submit({update(3,0),update(3,1),update(3,2)});
    check(!c->stopped(0) && c->count() == 1, "Subtitle replacement never cancels active recognition");
    check(scheduler.image_bytes_in_use() == 32, "Subtitle active plus latest per-region pending bounded");
    clock.milliseconds = 300;
    c->release(OcrStatus::success,"brief\nsubtitle");
    const auto first = completion(scheduler);
    check(first.result.identity.sequence_id == 1 && first.result.sample_age == std::chrono::milliseconds(300) &&
        first.result.acquired_at == std::chrono::steady_clock::time_point{}, "Newer pending samples do not reject active result and report acquisition age");
    const auto first_state = scheduler.region_state(0);
    check(first_state.identity.sequence_id == 1 && first_state.text_utf8 == "brief\nsubtitle" &&
        first_state.work_pending && first_state.display_expires_at == std::chrono::steady_clock::time_point{} + std::chrono::milliseconds(1500),
        "Accepted state identifies actual sample while newer work is pending");
    for (std::size_t index = 1; index <= 3; ++index) {
        await([&] { return c->count() == index + 1; });
        const auto call = c->call(index);
        check(call.identity.region_index == index % 3 && call.identity.sequence_id == (index == 3 ? 5U : 3U),
            "Subtitle newest pending serviced fairly under hot region replacement");
        if (index < 3) { scheduler.submit({update(index+3,0)}); }
        c->release(); completion(scheduler);
    }
    scheduler.submit({update(4,0)});
    check(!scheduler.region_state(0).work_pending && scheduler.region_state(0).identity.sequence_id == 5,
        "Nonincreasing subtitle sequences cannot replace accepted state");
    clock.milliseconds = 1500;
    const auto expired = scheduler.region_state(0);
    check(expired.status == OcrStatus::expired && expired.text_utf8.empty() &&
        expired.sample_age == std::chrono::milliseconds(1500), "No-frame timer observation expires display at acquisition TTL");
    check(!scheduler.poll(), "Display expiration never fabricates a successful empty observation");
    shutdown(scheduler,c);
}
void subtitle_freshness_and_deadline() {
    FakeClock clock;
    auto c = std::make_shared<Control>();
    auto options = clock.options(); options.timeout = std::chrono::milliseconds(500);
    OcrScheduler scheduler(factory(c), options); scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    clock.milliseconds = 400;
    scheduler.submit({update(1)}); await([&] { return c->count() == 1; });
    check(c->call(0).deadline == std::chrono::steady_clock::time_point{} + std::chrono::milliseconds(900),
        "Provider deadline respects shorter invocation timeout");
    scheduler.submit({update(2)});
    clock.milliseconds = 1501;
    c->release(OcrStatus::success,"too old");
    auto late = completion(scheduler);
    check(late.result.status == OcrStatus::expired && late.result.text_utf8.empty() && !late.text_changed,
        "Acquisition-expired active completion is unavailable rather than empty success");
    await([&] { return scheduler.completion_ready(); });
    check(c->count() == 1, "Expired pending job discarded before provider launch");
    const auto stale = scheduler.poll();
    check(stale && stale->result.status == OcrStatus::expired && scheduler.image_bytes_in_use() == 0,
        "Discarded pending storage released and expiration explicit");
    scheduler.submit({update(3,0,11,7,4,2,1600)});
    check(scheduler.region_state(0).status == OcrStatus::expired && scheduler.image_bytes_in_use() == 0,
        "Future acquisition time cannot produce negative age or enter provider");
    clock.milliseconds = 1900;
    scheduler.submit({update(4,0,11,7,4,2,500)}); await([&] { return c->count() == 2; });
    check(c->call(1).deadline == std::chrono::steady_clock::time_point{} + std::chrono::milliseconds(2000),
        "Provider deadline clipped to sample remaining age");
    clock.milliseconds = 2000;
    c->release();
    const auto boundary = completion(scheduler);
    check(boundary.result.status == OcrStatus::success &&
        boundary.result.acquired_at == std::chrono::steady_clock::time_point{} + std::chrono::milliseconds(500) &&
        boundary.result.sample_age == std::chrono::milliseconds(1500),
        "Recognition age boundary inclusive and acquisition metadata authored by scheduler");
    check(scheduler.region_state(0).status == OcrStatus::expired, "Display TTL independently expires at its boundary");
    clock.milliseconds = 3000;
    scheduler.submit({update(5,0,11,7,4,2,1499)});
    check(scheduler.image_bytes_in_use() == 0 && c->count() == 2, "Already stale admission does not allocate or launch");
    scheduler.submit({update(6,0,11,7,4,2,3000)}); await([&] { return c->count() == 3; });
    scheduler.reset(); scheduler.configure(7,11,1);
    check(c->stopped(2) && scheduler.region_state(0).phase == OcrPhase::waiting,
        "Subtitle reset cancels active and clears view immediately");
    scheduler.submit({update(1,0,11,7,4,2,3000)});
    c->release(OcrStatus::success,"old epoch"); await([&] { return scheduler.completion_ready(); });
    check(!scheduler.poll(), "Late subtitle epoch result rejected");
    await([&] { return c->count() == 4; }); c->release(OcrStatus::success,"fresh epoch");
    check(completion(scheduler).result.text_utf8 == "fresh epoch", "Repeated sequence accepted in fresh epoch");
    shutdown(scheduler,c);
}
void posted_work_snapshot(bool subtitle) {
    FakeClock clock;
    auto c = std::make_shared<Control>();
    OcrScheduler scheduler(factory(c), subtitle ? clock.options() : OcrSchedulerOptions{});
    scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    check(!scheduler.has_work(), "Configured empty scheduler has no work");
    scheduler.submit({update(1)}); await([&] { return c->count() == 1; });
    check(scheduler.has_work(), "Active invocation included in work snapshot");
    c->release(); await([&] { return scheduler.completion_ready(); });
    check(scheduler.has_work(), "Posted completion remains work until owner drains it");
    if (subtitle) { check(scheduler.region_state(0).work_pending, "Subtitle regional work includes posted completion"); }
    scheduler.reset();
    check(scheduler.has_work(), "Invalidated posted completion still needs drain");
    check(!scheduler.poll() && !scheduler.has_work(), "Draining invalidated completion clears atomic work snapshot");
    shutdown(scheduler,c);
}
void extreme_clock_arithmetic() {
    using Clock = std::chrono::steady_clock;
    using Rep = Clock::duration::rep;
    const auto input_at = [](std::uint64_t sequence, Clock::time_point acquired) {
        auto input = update(sequence);
        auto metadata = input.crop->metadata(); metadata.acquired_at = acquired;
        input.crop = Frame::copy(metadata, input.crop->pixels());
        return input;
    };
    {
        std::atomic<Rep> ticks{Clock::duration::min().count()};
        OcrSchedulerOptions options;
        options.admission_policy = OcrAdmissionPolicy::subtitle_latest_pending;
        options.now = [&] { return Clock::time_point(Clock::duration(ticks.load())); };
        auto c = std::make_shared<Control>();
        OcrScheduler scheduler(factory(c),options); scheduler.configure(7,11,1);
        Cleanup cleanup{c};
        scheduler.submit({input_at(1,Clock::time_point::min())}); await([&] { return c->count() == 1; });
        check(c->call(0).deadline == Clock::time_point::min() + std::chrono::milliseconds(1500),
            "Minimum acquisition clock has representable bounded deadline");
        c->release(); check(completion(scheduler).result.sample_age == std::chrono::milliseconds::zero(),
            "Minimum timepoint can complete without overflow");
        scheduler.submit({input_at(2,Clock::time_point::min())}); await([&] { return c->count() == 2; });
        ticks = Clock::duration::max().count();
        const auto view = scheduler.region_state(0);
        check(view.status == OcrStatus::expired && view.sample_age > options.max_recognition_age,
            "Cross-range display age and expiry never subtract signed clock ticks");
        c->release();
        const auto expired = completion(scheduler);
        check(expired.result.status == OcrStatus::expired && expired.result.sample_age > options.max_recognition_age,
            "Cross-range completion age cannot wrap into fresh acceptance");
        scheduler.submit({input_at(3,Clock::time_point::min())});
        check(!scheduler.has_work(), "Ancient minimum-timepoint admission rejected without allocation");
        shutdown(scheduler,c);
    }
    {
        const auto acquired = Clock::time_point::max() - std::chrono::milliseconds(100);
        std::atomic<Rep> ticks{acquired.time_since_epoch().count()};
        OcrSchedulerOptions options;
        options.admission_policy = OcrAdmissionPolicy::subtitle_latest_pending;
        options.now = [&] { return Clock::time_point(Clock::duration(ticks.load())); };
        auto c = std::make_shared<Control>();
        OcrScheduler scheduler(factory(c),options); scheduler.configure(7,11,1);
        Cleanup cleanup{c};
        scheduler.submit({input_at(1,Clock::time_point::max())});
        check(!scheduler.has_work() && scheduler.region_state(0).status == OcrStatus::expired,
            "Maximum future timepoint rejected without subtraction");
        scheduler.submit({input_at(2,acquired)}); await([&] { return c->count() == 1; });
        check(c->call(0).deadline == Clock::time_point::max(), "Deadline additions saturate at maximum timepoint");
        c->release(); completion(scheduler);
        check(scheduler.region_state(0).display_expires_at == Clock::time_point::max(),
            "Display TTL addition saturates rather than wrapping");
        ticks = Clock::duration::max().count();
        check(scheduler.region_state(0).status == OcrStatus::expired, "Saturated TTL expires at maximum timepoint");
        shutdown(scheduler,c);
    }
}
RegionUpdate glyph_fixture(std::uint64_t sequence) {
    constexpr std::size_t width = 100, height = 60;
    std::vector<std::byte> pixels(width * height * 4, std::byte{0});
    for (std::size_t y = 20; y < 28; ++y) {
        for (const auto left : {35U,50U}) {
            for (std::size_t x = left; x < left + 3; ++x) {
                for (std::size_t channel = 0; channel < 3; ++channel) {
                    pixels[(y * width + x) * 4 + channel] = std::byte{255};
                }
            }
        }
    }
    return {0,11,{300,500,width,height},Frame::copy({7,sequence,{},width,height,width*4,
        PixelFormat::bgra8,ColorSpace::srgb_sdr,{}},pixels)};
}
void mask_pixels_punctuation_and_guards() {
    constexpr std::size_t width = 100, height = 70;
    std::vector<std::uint8_t> gray(width * height, 30), visited(gray.size());
    std::vector<std::size_t> stack(gray.size());
    std::vector<SubtitleComponent> components(subtitle_component_capacity);
    const auto rectangle = [&](std::size_t x, std::size_t y, std::size_t w, std::size_t h, std::uint8_t value) {
        for (auto row = y; row < y + h; ++row) {
            std::fill_n(gray.begin() + row * width + x, w, value);
        }
    };
    const auto find = [&](SubtitlePreparationMode mode) {
        return find_subtitle_bounds(gray, width, height, {visited, stack, components}, mode);
    };
    for (const auto y : {20U, 40U}) {
        rectangle(35, y, 3, 8, 230); rectangle(50, y, 3, 8, 230);
        rectangle(44, y + 7, 1, 1, 200); // Isolated period, one pixel.
        rectangle(41, y + 4, 3, 1, 200); // Thin disconnected hyphen.
        rectangle(51, y - 3, 1, 1, 200); // Disconnected dot above a glyph.
    }
    rectangle(60, 0, 1, height, 255); // Rejected edge scenery within padded union.
    const auto result = find(SubtitlePreparationMode::glyph_mask_v3);
    check(result.status == SubtitlePreparationStatus::candidate && result.line_count == 2,
        "Mask preserves two-line localization with small punctuation excluded from anchoring");
    std::vector<std::uint8_t> output(result.bounds.width * result.bounds.height, 77);
    check(render_subtitle_candidate(gray, width, height, result, visited,
        SubtitlePreparationMode::glyph_mask_v3, output), "Mask renderer accepts exact-sized owned output");
    const auto rendered = [&](std::size_t x, std::size_t y) {
        return output[(y - result.bounds.y) * result.bounds.width + x - result.bounds.x];
    };
    for (const auto y : {20U, 40U}) {
        check(rendered(36, y + 4) == 25 && rendered(44, y + 7) == 55 &&
            rendered(41, y + 4) == 55 && rendered(51, y - 3) == 55,
            "Original grayscale survives inversion for glyphs, one-pixel periods, thin hyphens and dots in both lines");
        check(rendered(34, y + 4) == 225 && rendered(33, y + 4) == 255 && rendered(60, y + 4) == 255,
            "Fixed one-pixel original-gray halo preserves edge context and excludes distant rejected scenery");
    }
    const auto saved = output;
    auto invalid = result; invalid.bounds.x = width;
    check(!render_subtitle_candidate(gray, width, height, invalid, visited,
        SubtitlePreparationMode::glyph_mask_v3, output) && output == saved,
        "Invalid bounds do not partially write output");
    check(!render_subtitle_candidate(gray, width, height, result, {},
        SubtitlePreparationMode::glyph_mask_v3, output) && output == saved,
        "Missing mask membership does not partially write output");
    check(!render_subtitle_candidate(gray, width, height, result, visited,
        SubtitlePreparationMode::glyph_mask_v3, std::span(output).first(output.size() - 1)) && output == saved,
        "Wrong output extent does not partially write output");
    check(!render_subtitle_candidate(gray, 0, height, result, visited,
        SubtitlePreparationMode::glyph_mask_v3, output) && output == saved &&
        !render_subtitle_candidate(gray, std::numeric_limits<std::size_t>::max(), 2, result, visited,
        SubtitlePreparationMode::glyph_mask_v3, output) && output == saved,
        "Zero and overflowing input dimensions do not write output");
    const auto legacy = find(SubtitlePreparationMode::glyph_union_v2);
    check(legacy.bounds.x == result.bounds.x && legacy.bounds.y == result.bounds.y &&
        legacy.bounds.width == result.bounds.width && legacy.bounds.height == result.bounds.height,
        "Mask membership does not change legacy component grouping or source-coordinate bounds");
    check(render_subtitle_candidate(gray, width, height, legacy, {},
        SubtitlePreparationMode::glyph_union_v2, output), "Legacy renderer needs no mask");
    for (std::size_t y = 0; y < legacy.bounds.height; ++y) {
        for (std::size_t x = 0; x < legacy.bounds.width; ++x) {
            check(output[y * legacy.bounds.width + x] == gray[(y + legacy.bounds.y) * width + x + legacy.bounds.x],
                "Legacy renderer retains original antialias and background pixels");
        }
    }
    std::fill(gray.begin(), gray.end(), 255);
    check(find(SubtitlePreparationMode::glyph_mask_v3).status == SubtitlePreparationStatus::no_candidate,
        "Bright-majority full ROI conservatively preserves original pixels as fallback");
    std::fill(gray.begin(), gray.end(), 30);
    rectangle(20, 10, 60, 50, 255);
    rectangle(30, 20, 13, 15, 0); rectangle(48, 20, 13, 15, 0);
    rectangle(34, 25, 5, 5, 255); rectangle(52, 25, 5, 5, 255);
    check(find(SubtitlePreparationMode::glyph_union_v2).status == SubtitlePreparationStatus::candidate &&
        find(SubtitlePreparationMode::glyph_mask_v3).status == SubtitlePreparationStatus::no_candidate,
        "Partial white backplate is rejected by selected-candidate polarity despite dark-majority full ROI");
    std::fill(gray.begin(), gray.end(), 30); rectangle(40, 25, 1, 1, 255); rectangle(50, 25, 3, 1, 255);
    check(find(SubtitlePreparationMode::glyph_mask_v3).status == SubtitlePreparationStatus::no_candidate,
        "Tiny-only pixels do not manufacture a subtitle candidate");
    check(find_subtitle_bounds(gray, width, height, {{}, stack, components},
        SubtitlePreparationMode::glyph_mask_v3).status == SubtitlePreparationStatus::resource_limit,
        "Mask mode validates full workspace before polarity early return");
}
void preparation_ownership_and_budget(OcrPreparationProfile profile = OcrPreparationProfile::glyph_union_v2) {
    FakeClock clock;
    auto c = std::make_shared<Control>(); c->retain = true;
    auto options = clock.options(); options.preparation_profile = profile;
    std::size_t peak = 0, allocations = 0;
    OcrScheduler* observer = nullptr;
    options.before_image_allocation = [&](std::size_t) {
        ++allocations; peak = std::max(peak, observer->image_bytes_in_use());
    };
    OcrScheduler scheduler(factory(c),options); observer = &scheduler; scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    auto fixture = glyph_fixture(1); std::weak_ptr<const Frame> weak = fixture.crop;
    scheduler.submit({std::move(fixture)}); check(weak.expired(), "Prepared input releases original pipeline Frame ownership");
    await([&] { return c->count() == 1; });
    const auto call = c->call(0);
    constexpr std::size_t prepared_bytes = 34 * 24;
    constexpr std::size_t original_bytes = 100 * 60;
    constexpr std::size_t component_bytes = 4096 * 5 * sizeof(std::size_t);
    check(call.width == 34 && call.height == 24 && call.pixels.size() == prepared_bytes &&
        call.bounds.x == 300 && call.bounds.y == 500 && call.bounds.width == 100 && call.bounds.height == 60 &&
        call.prepared_bounds && call.prepared_bounds->x == 327 && call.prepared_bounds->y == 512 &&
        call.prepared_bounds->width == 34 && call.prepared_bounds->height == 24,
        "Localized recognition uses native pixels and keeps original plus absolute prepared provenance");
    std::vector<std::uint8_t> expected(prepared_bytes,0);
    for (std::size_t y = 8; y < 16; ++y) {
        for (const auto left : {8U,23U}) {
            for (std::size_t x = left; x < left + 3; ++x) { expected[y*34+x] = 255; }
        }
    }
    if (profile == OcrPreparationProfile::glyph_mask_v3) {
        for (auto& value : expected) { value = 255 - value; }
    }
    check(call.pixels == expected, "Selected profile renders original grayscale or component membership without rescaling");
    check(allocations == 3 && peak == original_bytes * (2 + sizeof(std::size_t)) + component_bytes + prepared_bytes &&
        scheduler.image_bytes_in_use() == prepared_bytes,
        "Original, visited, index stack, components and output share ledger during preparation");
    scheduler.reset(); scheduler.configure(7,11,1);
    check(scheduler.image_bytes_in_use() == prepared_bytes, "Prepared provider-held allocation charged across reset");
    c->release(); await([&] { return scheduler.completion_ready(); }); check(!scheduler.poll(), "Prepared old epoch result discarded");
    c->clear_retained(); check(scheduler.image_bytes_in_use() == 0, "Final prepared owner releases ledger reservation");
    scheduler.submit({update(2,0,11,7,100,60)}); await([&] { return c->count() == 2; });
    const auto fallback = c->call(1);
    check(fallback.width == 100 && fallback.height == 60 && !fallback.prepared_bounds &&
        fallback.pixels == std::vector<std::uint8_t>(original_bytes,42),
        "Uncertain no-candidate result uses frozen unchanged full-ROI fallback");
    c->release(); completion(scheduler); c->clear_retained();
    scheduler.submit({update(3,0,11,7,2048,2048)});
    check(scheduler.image_bytes_in_use() == 0 && !scheduler.has_work(),
        "Workspace beyond shared 20 MiB budget fails without dispatch or leaked grayscale");
    shutdown(scheduler,c);
}
void preparation_result_provenance() {
    for (const auto profile : {OcrPreparationProfile::baseline, OcrPreparationProfile::glyph_union_v2,
        OcrPreparationProfile::glyph_mask_v3}) {
        FakeClock clock;
        auto c = std::make_shared<Control>();
        auto options = clock.options(); options.preparation_profile = profile;
        OcrScheduler scheduler(factory(c), options); scheduler.configure(7, 11, 1);
        Cleanup cleanup{c};
        scheduler.submit({glyph_fixture(1)}); await([&] { return c->count() == 1; });
        c->release(); const auto candidate = completion(scheduler).result;
        const auto prepared = profile != OcrPreparationProfile::baseline;
        check(candidate.preparation_profile == profile && candidate.source_bounds.x == 300 &&
            candidate.source_bounds.y == 500 && candidate.source_bounds.width == 100 &&
            candidate.source_bounds.height == 60 && candidate.prepared_bounds.has_value() == prepared &&
            (!prepared || (candidate.prepared_bounds->x == 327 && candidate.prepared_bounds->y == 512 &&
                candidate.prepared_bounds->width == 34 && candidate.prepared_bounds->height == 24)),
            "Scheduler overwrites forged provider profile and candidate bounds using immutable input provenance");
        const auto view = scheduler.region_state(0);
        check(view.preparation_profile == profile && view.source_bounds.x == 300 &&
            view.prepared_bounds.has_value() == prepared,
            "Latest accepted region exposes actual preparation outcome in source coordinates");
        scheduler.submit({update(2, 0, 11, 7, 100, 60)}); await([&] { return c->count() == 2; });
        c->release(OcrStatus::process_failure);
        const auto fallback = completion(scheduler).result;
        const auto fallback_call = c->call(1);
        check(fallback.preparation_profile == profile && !fallback.prepared_bounds &&
            fallback.source_bounds.x == fallback_call.bounds.x && fallback.source_bounds.width == 100 &&
            scheduler.region_state(0).preparation_profile == profile && !scheduler.region_state(0).prepared_bounds,
            "Provider failure still reports authoritative raw or full-ROI fallback, never forged candidate geometry");
        shutdown(scheduler, c);
    }
}
void preparation_allocation_failures(OcrPreparationProfile profile = OcrPreparationProfile::glyph_union_v2) {
    for (std::size_t failure_stage = 1; failure_stage <= 3; ++failure_stage) {
        FakeClock clock;
        auto c = std::make_shared<Control>();
        auto options = clock.options(); options.preparation_profile = profile;
        std::size_t stage = 0;
        options.before_image_allocation = [&](std::size_t) { if (++stage == failure_stage) { throw std::bad_alloc(); } };
        OcrScheduler scheduler(factory(c),options); scheduler.configure(7,11,1);
        Cleanup cleanup{c};
        scheduler.submit({glyph_fixture(1)});
        check(scheduler.region_state(0).status == OcrStatus::resource_limit && !scheduler.has_work() &&
            scheduler.image_bytes_in_use() == 0 && c->count() == 0,
            "Original/scratch/final output allocation faults release all reservations and report resource limit");
        shutdown(scheduler,c);
    }
}
void preparation_preserves_legacy_admission(OcrPreparationProfile profile = OcrPreparationProfile::glyph_union_v2) {
    FakeClock clock;
    auto c = std::make_shared<Control>();
    auto options = clock.options();
    options.admission_policy = OcrAdmissionPolicy::stable_latest;
    options.preparation_profile = profile;
    OcrScheduler scheduler(factory(c),options); scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    scheduler.submit({glyph_fixture(1)}); await([&] { return c->count() == 1; });
    scheduler.submit({glyph_fixture(2)});
    check(c->stopped(0), "Explicit preparation profile does not change legacy cancellation policy");
    c->release(); await([&] { return scheduler.completion_ready(); });
    check(!scheduler.poll(), "Legacy superseded prepared completion remains rejected");
    await([&] { return c->count() == 2; });
    check(c->call(1).width == 34 && c->call(1).prepared_bounds.has_value(),
        "Preparation selection is independent of subtitle admission policy");
    c->release(); completion(scheduler);
    shutdown(scheduler,c);
}
void pipeline_crop_release() {
    auto c = std::make_shared<Control>();
    RegionPipeline pipeline;
    pipeline.configure({7,4,2,{0,0,1,1},std::vector<NormalizedRegion>(3,{0,0,1,1})});
    OcrScheduler scheduler(factory(c)); scheduler.configure(7,pipeline.generation(),3);
    Cleanup cleanup{c};
    std::uint64_t sequence = 0;
    for (int batch = 0; batch < 4; ++batch) {
        const auto value = static_cast<unsigned>(batch*32);
        const auto time = batch*400;
        check(pipeline.process(*frame(++sequence,value,4,2,7,time)).empty(), "Pipeline starts visual observation");
        check(pipeline.process(*frame(++sequence,value,4,2,7,time+100)).empty(), "Pipeline waits for stability");
        auto updates = pipeline.process(*frame(++sequence,value,4,2,7,time+300));
        check(updates.size() == 3, "All next three-region batches admitted while OCR remains active");
        std::array<std::weak_ptr<const Frame>,3> crops;
        for (std::size_t i = 0; i < 3; ++i) { crops[i] = updates[i].crop; }
        scheduler.submit(std::move(updates));
        for (const auto& crop : crops) { check(crop.expired(), "No pipeline crop reaches worker or pending queue"); }
        if (batch == 0) { await([&] { return c->count() == 1; }); }
    }
    await([&] { return c->stopped(0); });
    check(c->count() == 1, "Active job remains single while next three batches replace pending work");
    shutdown(scheduler,c);
}
void owner_contract_and_cooperative_shutdown() {
    auto c = std::make_shared<Control>();
    OcrScheduler scheduler(factory(c)); scheduler.configure(7,11,1);
    Cleanup cleanup{c};
    std::atomic<unsigned> rejected{0};
    std::thread outsider([&] {
        const auto attempt = [&](auto action) { try { action(); } catch (const std::logic_error&) { ++rejected; } };
        attempt([&] { scheduler.configure(7,11,1); }); attempt([&] { scheduler.reset(); });
        attempt([&] { scheduler.submit({}); }); attempt([&] { scheduler.poll(); });
        attempt([&] { scheduler.region_state(0); }); attempt([&] { scheduler.image_bytes_in_use(); });
        attempt([&] { scheduler.request_shutdown(); }); attempt([&] { scheduler.shutdown_complete(); });
        attempt([&] { scheduler.completion_ready(); });
        attempt([&] { scheduler.has_work(); });
    }); outsider.join();
    check(rejected == 10, "Every scheduler control/observer rejects nonowner thread");
    rejects([&] { scheduler.configure(7,11,4); });
    rejects([&] { scheduler.region_state(1); });
    scheduler.submit({update(1)}); await([&] { return c->count() == 1; });
    // Equivalent portable boundary to a blocked provider I/O operation: stop
    // releases its gate without owner join. Windows pipe termination is deferred.
    shutdown(scheduler,c);
    check(c->stopped(0) && scheduler.image_bytes_in_use() == 0 && !scheduler.poll(), "Cooperative shutdown cancels and releases without publishing obsolete result");
    scheduler.request_shutdown();
    rejects([&] { scheduler.configure(7,11,1); });
}
void provider_startup_failure() {
    OcrScheduler scheduler([]() -> std::unique_ptr<OcrProvider> { throw std::runtime_error("private diagnostic"); });
    scheduler.configure(7,11,1); scheduler.submit({update(1)});
    const auto result = completion(scheduler);
    check(result.result.status == OcrStatus::unavailable && result.result.text_utf8.empty(), "Factory failure is fixed unavailable status");
    scheduler.request_shutdown(); await([&] { return scheduler.shutdown_complete(); });
}
}
int main() {
    try {
        lifecycle_and_conversion(); latest_and_round_robin(); identity_and_posted_completion(); text_and_failures();
        allocation_failure(); aggregate_budget_across_reset(); pipeline_crop_release();
        owner_contract_and_cooperative_shutdown(); provider_startup_failure();
        subtitle_progress_and_fairness(); subtitle_freshness_and_deadline(); aggregate_budget_across_reset(true);
        posted_work_snapshot(false); posted_work_snapshot(true); extreme_clock_arithmetic();
        mask_pixels_punctuation_and_guards();
        preparation_ownership_and_budget(); preparation_allocation_failures();
        preparation_preserves_legacy_admission();
        preparation_ownership_and_budget(OcrPreparationProfile::glyph_mask_v3);
        preparation_allocation_failures(OcrPreparationProfile::glyph_mask_v3);
        preparation_preserves_legacy_admission(OcrPreparationProfile::glyph_mask_v3);
        preparation_result_provenance();
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    std::cout << "OCR scheduler deterministic fake-provider tests passed\n";
}
