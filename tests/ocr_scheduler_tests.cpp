#include "companion/ocr.hpp"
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
    std::uint64_t session = 7, std::size_t width = 4, std::size_t height = 2) {
    return {region, generation, {3, 5, width, height}, frame(sequence, 42, width, height, session)};
}
struct Call {
    OcrIdentity identity;
    PixelRegion bounds;
    std::vector<std::uint8_t> pixels;
    std::chrono::steady_clock::time_point deadline;
    bool stopped = false;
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
                {input.image->pixels().begin(), input.image->pixels().end()}, deadline, false});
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
void aggregate_budget_across_reset() {
    auto c = std::make_shared<Control>(); c->retain = true;
    OcrScheduler scheduler(factory(c)); scheduler.configure(7,11,3);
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
    }); outsider.join();
    check(rejected == 9, "Every scheduler control/observer rejects nonowner thread");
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
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    std::cout << "OCR scheduler deterministic fake-provider tests passed\n";
}
