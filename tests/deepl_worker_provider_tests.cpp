#include "companion/translation.hpp"
#include "companion/windows/deepl_worker_provider.hpp"
#include <windows.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

// Offline DeepL worker bridge tests: every child is the fake fixture exe; no
// credential, config, network or API is touched. All English/Turkish strings
// are synthetic fixtures invented for this suite, never real game text.
using namespace companion;
using namespace companion::windows;
namespace {

void check(bool value, const char* reason) { if (!value) { throw std::runtime_error(reason); } }
template<class F> void await(F ready) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!ready()) {
        check(std::chrono::steady_clock::now() < until, "DeepL worker test watchdog");
        Sleep(5);
    }
}

// Synthetic Turkish fixture; byte-identical to the fake child's reply.
std::string fixture_turkish() {
    return "Merhaba d\xC3\xBCnya, macera ba\xC5\x9Fl\xC4\xB1yor.\n"
        "\xC4\xB0kinci sat\xC4\xB1r burada; \xC5\x9F" "ehir g\xC3\xBCvendeyiz.";
}

struct Control {
    std::mutex mutex;
    std::vector<TranslationResult> raw; // Provider-level results (worker thread).
    std::chrono::milliseconds timeout{1000};
    bool constructed = false;
    bool construction_available = false;
    std::size_t raw_size() {
        std::lock_guard lock(mutex);
        return raw.size();
    }
    TranslationResult raw_at(std::size_t index) {
        std::lock_guard lock(mutex);
        return raw.at(index);
    }
};
class RecordingProvider final : public TranslationProvider {
public:
    RecordingProvider(DeeplWorkerOptions options, std::shared_ptr<Control> control)
        : provider_(std::move(options)), control_(std::move(control)) {
        std::lock_guard lock(control_->mutex);
        control_->constructed = true;
        control_->construction_available = provider_.available();
    }
    TranslationResult translate(const TranslationInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point) override {
        // The recording deadline bounds every fixture; production observes
        // the scheduler deadline through the same provider contract.
        auto result = provider_.translate(input, stop, std::chrono::steady_clock::now() + control_->timeout);
        std::lock_guard lock(control_->mutex);
        control_->raw.push_back(result);
        return result;
    }
private:
    DeeplWorkerProvider provider_;
    std::shared_ptr<Control> control_;
};

std::filesystem::path write_config(const std::filesystem::path& directory, const std::string& mode) {
    const auto config = directory / (mode + ".cfg");
    { std::ofstream output(config, std::ios::trunc); output << "fixture"; }
    return config;
}
DeeplWorkerOptions provider_options(const std::filesystem::path& child, const std::filesystem::path& config) {
    DeeplWorkerOptions options;
    options.python_executable = child;
    options.bootstrap = config.parent_path() / "boot.py";
    options.configuration = config;
    options.provider_fingerprint = std::string(64, '1');
    return options;
}
TranslationSchedulerOptions scheduler_options() {
    TranslationSchedulerOptions options;
    options.provider_identity = std::string(64, '1');
    return options;
}
TranslationObservation observation(std::uint64_t sequence, std::uint64_t revision, const std::string& text,
    TranslationAdmission admission = TranslationAdmission::confirmed_source,
    std::chrono::steady_clock::time_point acquired = std::chrono::steady_clock::now()) {
    TranslationObservation value;
    value.identity = {7, 11, 1, sequence, revision, 0};
    value.source_text = text;
    value.admission = admission;
    value.acquired_at = acquired;
    return value;
}
DWORD read_pid(const std::filesystem::path& config) {
    auto pid_file = config;
    pid_file.replace_extension(".pid");
    DWORD pid = 0;
    await([&] { std::ifstream input(pid_file); return static_cast<bool>(input >> pid) && pid != 0; });
    return pid;
}
unsigned long read_count(const std::filesystem::path& config) {
    auto count_file = config;
    count_file.replace_extension(".count");
    unsigned long value = 0;
    std::ifstream input(count_file);
    input >> value;
    return value;
}
std::string read_last_request(const std::filesystem::path& config) {
    auto request_file = config;
    request_file.replace_extension(".lastreq");
    std::ifstream input(request_file);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}
struct ChildWatch {
    explicit ChildWatch(DWORD pid) : process(OpenProcess(SYNCHRONIZE, FALSE, pid)) {}
    ~ChildWatch() { if (process) { CloseHandle(process); } }
    ChildWatch(const ChildWatch&) = delete;
    ChildWatch& operator=(const ChildWatch&) = delete;
    bool exited(unsigned milliseconds = 3000) const {
        return process && WaitForSingleObject(process, milliseconds) == WAIT_OBJECT_0;
    }
    HANDLE process = nullptr;
};
struct CompletionLog {
    std::vector<TranslationCompletion> entries;
    void poll_once(TranslationScheduler& scheduler) {
        if (auto completion = scheduler.poll()) { entries.push_back(std::move(*completion)); }
    }
    template<class F> void await_condition(TranslationScheduler& scheduler, F ready) {
        await([&] { poll_once(scheduler); return ready(); });
    }
    void await_entries(TranslationScheduler& scheduler, std::size_t count) {
        await_condition(scheduler, [&] { return entries.size() == count; });
    }
};

// 1. Construction and readiness: eager spawn succeeds against a live child and
// fails typed against a missing executable.
void test_construction(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "construction";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "success");
    {
        auto control = std::make_shared<Control>();
        TranslationScheduler scheduler([options = provider_options(child, config), control] {
            return std::make_unique<RecordingProvider>(options, control);
        }, scheduler_options());
        scheduler.configure(7, 11);
        await([&] { std::lock_guard lock(control->mutex); return control->constructed; });
        check(control->construction_available, "Live child made the worker available");
        check(scheduler.submit(observation(1, 0, "The quiet harbor sleeps tonight.")),
            "First confirmed submission admitted");
        CompletionLog completions;
        completions.await_entries(scheduler, 1);
        check(completions.entries[0].result.status == TranslationStatus::success, "Warm request succeeded");
        scheduler.request_shutdown();
        await([&] { return scheduler.shutdown_complete(); });
    }
    {
        auto control = std::make_shared<Control>();
        TranslationScheduler scheduler([options = provider_options(root / "missing.exe", config), control] {
            return std::make_unique<RecordingProvider>(options, control);
        }, scheduler_options());
        scheduler.configure(7, 11);
        await([&] { std::lock_guard lock(control->mutex); return control->constructed; });
        check(!control->construction_available, "Missing executable leaves the worker unavailable");
        check(scheduler.submit(observation(1, 0, "The quiet harbor sleeps tonight.")),
            "Submission is still admitted; the failure is typed");
        CompletionLog completions;
        completions.await_entries(scheduler, 1);
        check(completions.entries[0].result.status == TranslationStatus::unavailable, "Spawn failure is typed");
        scheduler.request_shutdown();
        await([&] { return scheduler.shutdown_complete(); });
    }
}

// 2. Success round trip with identity preservation and warm reuse.
void test_success_round_trip(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "success";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "success");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    check(scheduler.submit(observation(1, 0, "The quiet harbor sleeps tonight.")), "First submission admitted");
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    const auto& first = completions.entries[0].result;
    check(first.status == TranslationStatus::success, "Success status");
    check(first.identity == TranslationIdentity{7, 11, 1, 1, 0, 0}, "Identity preserved");
    check(first.text_utf8 == fixture_turkish(), "Multiline UTF-8 Turkish fixture");
    check(!first.from_cache, "First result was billable");
    check(first.context_used == false && first.sent_context_count == 0, "No context was sent");
    check(first.billed_characters.has_value() && *first.billed_characters == 42, "Billed metadata preserved");
    check(first.model_type_used == "quality_optimized" && first.model_type_requested == "quality_optimized",
        "Model metadata preserved");
    auto view = scheduler.region_state();
    check(view.phase == TranslationPhase::terminal && view.status == TranslationStatus::success,
        "Terminal success view");
    check(view.text_utf8 == fixture_turkish(), "View displays the Turkish fixture");
    check(!view.work_pending, "No pending work after completion");
    const auto request = read_last_request(config);
    check(request.find("\"source_language\":\"en\"") != std::string::npos, "Request bound to English source");
    check(request.find("The quiet harbor sleeps tonight.") != std::string::npos, "Exact approved source sent");
    check(read_count(config) == 1, "One child request so far");
    const DWORD warm_pid = read_pid(config);
    check(scheduler.submit(observation(2, 0, "A lantern swings above the deck.")), "Second submission admitted");
    view = scheduler.region_state();
    check(view.identity == TranslationIdentity{7, 11, 1, 2, 0, 0}, "Pending view names the second source");
    check(view.phase == TranslationPhase::pending && view.work_pending && !view.status,
        "Second source is pending while its reply is unconsumed");
    check(view.text_utf8.empty() && !view.acquired_at && !view.display_expires_at && !view.from_cache,
        "Pending view carries no text or metadata from the first result");
    completions.await_entries(scheduler, 2);
    const auto& second = completions.entries[1].result;
    check(second.status == TranslationStatus::success, "Warm success");
    check(second.identity == TranslationIdentity{7, 11, 1, 2, 0, 0}, "Second identity preserved");
    check(read_count(config) == 2, "Second request billed");
    check(read_pid(config) == warm_pid, "Warm process reused");
    check(!completions.entries[1].text_changed, "Identical Turkish output is not reported as changed");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 3. Confirmed context history: only user-confirmed sources ever reach the
// provider; scene boundaries discard them.
void test_confirmed_context_history(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "context";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "success");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    CompletionLog completions;
    check(scheduler.submit(observation(1, 0, "The captain speaks first.")), "First confirmed source");
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.sent_context_count == 0, "Empty history sends no context");
    check(scheduler.submit(observation(2, 0, "The crew answers loudly.")), "Second confirmed source");
    completions.await_entries(scheduler, 2);
    check(completions.entries[1].result.sent_context_count == 1 && completions.entries[1].result.context_used,
        "One earlier confirmed source was sent");
    check(scheduler.submit(observation(3, 0, "A storm is rising fast.")), "Third confirmed source");
    completions.await_entries(scheduler, 3);
    check(completions.entries[2].result.sent_context_count == 2, "Two earlier confirmed sources were sent");
    check(scheduler.confirmed_history_size() == 3, "Confirmed history tracks confirmed sources");
    scheduler.advance_scene();
    check(scheduler.confirmed_history_size() == 0, "Scene boundary discards confirmed history");
    check(scheduler.submit(observation(4, 0, "A storm is rising fast.")), "Post-scene source admitted");
    completions.await_entries(scheduler, 4);
    check(completions.entries[3].result.sent_context_count == 0, "Old-scene context never reused");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 4. Timeout: the request deadline retires the stream; a fresh identity
// restarts a new child.
void test_timeout_restart(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "timeout";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "cancel_once");
    auto control = std::make_shared<Control>();
    control->timeout = std::chrono::milliseconds(600);
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    check(scheduler.submit(observation(1, 0, "The tide turns against us.")), "Stalled submission admitted");
    auto marker = config;
    marker.replace_extension(".once");
    await([&] { return std::filesystem::exists(marker) && read_count(config) == 1; });
    const DWORD stalled_pid = read_pid(config);
    ChildWatch watch(stalled_pid);
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.status == TranslationStatus::timeout, "Deadline typed as timeout");
    check(completions.entries[0].result.text_utf8.empty(), "Timed-out result carries no text");
    check(watch.exited(), "Stalled owned child terminated");
    check(scheduler.submit(observation(2, 0, "The tide turns again.")), "Fresh identity admitted");
    completions.await_entries(scheduler, 2);
    check(completions.entries[1].result.status == TranslationStatus::success, "Restart succeeded");
    check(completions.entries[1].result.identity.sequence_id == 2, "Restart identity preserved");
    check(read_pid(config) != stalled_pid, "Restart spawned a new owned child");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 5. A blocked pipe write stays inside the request deadline.
void test_blocked_write(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "blocked";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "blocked");
    auto control = std::make_shared<Control>();
    control->timeout = std::chrono::milliseconds(600);
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    // Longer than the pipe capacity so the write cannot complete without the child reading.
    check(scheduler.submit(observation(1, 0, std::string(5000, 'a'))), "Oversized-line submission admitted");
    const DWORD blocked_pid = read_pid(config);
    ChildWatch watch(blocked_pid);
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.status == TranslationStatus::timeout, "Blocked write timed out");
    check(watch.exited(), "Blocked owned child terminated");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 6. Cancellation through a trusted clear, then restart for a fresh identity.
void test_cancellation_clear_restart(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "cancel";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "cancel_once");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    check(scheduler.submit(observation(1, 0, "The lookout calls the coast.")), "Hanging submission admitted");
    auto marker = config;
    marker.replace_extension(".once");
    await([&] { return std::filesystem::exists(marker) && read_count(config) == 1; });
    const DWORD hung_pid = read_pid(config);
    ChildWatch watch(hung_pid);
    scheduler.clear_region();
    CompletionLog completions;
    completions.await_condition(scheduler, [&] { return scheduler.discarded_completions() == 1; });
    check(completions.entries.empty(), "Cancelled late reply never completed to the caller");
    await([&] { return control->raw_size() == 1; });
    check(control->raw_at(0).status == TranslationStatus::cancelled, "Clear cancelled the active request");
    check(watch.exited(), "Cancelled owned child terminated");
    auto view = scheduler.region_state();
    check(view.phase == TranslationPhase::cleared && view.text_utf8.empty(), "Verified clear emptied the view");
    check(scheduler.confirmed_history_size() == 1, "Clear kept the confirmed history");
    check(scheduler.submit(observation(2, 0, "Fresh text after the clear.")), "Post-clear submission admitted");
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.status == TranslationStatus::success, "Restart succeeded");
    check(completions.entries[0].result.identity.sequence_id == 2, "Restart bound the fresh identity");
    check(completions.entries[0].result.sent_context_count == 1, "Cleared scene kept confirmed context");
    check(read_pid(config) != hung_pid, "Restart spawned a new owned child");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 7. Stale-response discarding: a reply for an older identity never completes.
void test_stale_discard_replacement(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "stale";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "cancel_once");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    check(scheduler.submit(observation(1, 0, "The first synthetic line.")), "First submission admitted");
    auto marker = config;
    marker.replace_extension(".once");
    await([&] { return std::filesystem::exists(marker) && read_count(config) == 1; });
    const DWORD hung_pid = read_pid(config);
    ChildWatch watch(hung_pid);
    check(scheduler.submit(observation(2, 0, "The second synthetic line.")), "Replacement admitted");
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.identity.sequence_id == 2, "Only the newer identity completed");
    check(completions.entries[0].result.status == TranslationStatus::success, "Replacement succeeded");
    check(scheduler.discarded_completions() == 1, "Older reply discarded before display");
    await([&] { return control->raw_size() == 2; });
    check(control->raw_at(0).status == TranslationStatus::cancelled, "Superseded request was stopped");
    check(control->raw_at(0).identity.sequence_id == 1, "Superseded identity recorded");
    check(control->raw_at(1).status == TranslationStatus::success, "Replacement request succeeded");
    check(watch.exited(), "Superseded owned child terminated");
    check(read_pid(config) != hung_pid, "Replacement spawned a new owned child");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 8. Malformed and wrong-identity replies are rejected and the stream restarts.
void test_malformed_wrong_id(const std::filesystem::path& child, const std::filesystem::path& root) {
    for (const auto* mode : {"malformed", "wrong_id"}) {
        const auto directory = root / mode;
        std::filesystem::create_directories(directory);
        const auto config = write_config(directory, mode);
        auto control = std::make_shared<Control>();
        TranslationScheduler scheduler([options = provider_options(child, config), control] {
            return std::make_unique<RecordingProvider>(options, control);
        }, scheduler_options());
        scheduler.configure(7, 11);
        check(scheduler.submit(observation(1, 0, "Integrity check line.")), "Submission admitted");
        const DWORD poisoned_pid = read_pid(config);
        ChildWatch watch(poisoned_pid);
        CompletionLog completions;
        completions.await_entries(scheduler, 1);
        check(completions.entries[0].result.status == TranslationStatus::invalid_output,
            "Untrusted reply typed as invalid output");
        check(completions.entries[0].result.text_utf8.empty(), "Rejected reply carries no text");
        check(watch.exited(), "Untrusted stream retired the child");
        check(scheduler.submit(observation(2, 0, "Second integrity probe.")), "Second submission admitted");
        completions.await_entries(scheduler, 2);
        check(completions.entries[1].result.status == TranslationStatus::invalid_output,
            "Restarted poisoned stream is rejected again");
        check(completions.entries[1].result.text_utf8.empty(), "Rejected reply carries no text");
        check(read_pid(config) != poisoned_pid, "Rejection retired and restarted the child");
        scheduler.request_shutdown();
        await([&] { return scheduler.shutdown_complete(); });
    }
}

// 9. Typed quota/rate/auth/missing-key errors keep the warm worker usable.
void test_typed_provider_errors(const std::filesystem::path& child, const std::filesystem::path& root) {
    struct Case {
        const char* mode;
        TranslationStatus status;
        std::optional<unsigned> http;
    };
    const Case cases[] = {
        {"missing_key", TranslationStatus::credential_missing, {}},
        {"quota", TranslationStatus::quota_exhausted, 456u},
        {"rate", TranslationStatus::rate_limited, 429u},
        {"auth", TranslationStatus::auth_failed, 403u},
    };
    for (const auto& item : cases) {
        const auto directory = root / item.mode;
        std::filesystem::create_directories(directory);
        const auto config = write_config(directory, item.mode);
        auto control = std::make_shared<Control>();
        TranslationScheduler scheduler([options = provider_options(child, config), control] {
            return std::make_unique<RecordingProvider>(options, control);
        }, scheduler_options());
        scheduler.configure(7, 11);
        check(scheduler.submit(observation(1, 0, "Provider state probe.")), "Submission admitted");
        CompletionLog completions;
        completions.await_entries(scheduler, 1);
        const auto& failed = completions.entries[0].result;
        check(failed.status == item.status, "Typed provider error preserved");
        check(failed.text_utf8.empty(), "Provider error clears the displayed Turkish");
        check(failed.provider_http_status == item.http, "Allowlisted HTTP metadata preserved");
        auto view = scheduler.region_state();
        check(view.text_utf8.empty(), "Failure emptied the display");
        const DWORD warm_pid = read_pid(config);
        check(scheduler.submit(observation(2, 0, "Recovery after the provider error.")), "Next confirmation open");
        completions.await_entries(scheduler, 2);
        check(completions.entries[1].result.status == TranslationStatus::success, "Warm worker recovered");
        check(read_pid(config) == warm_pid, "Typed error kept the warm child");
        check(read_count(config) == 2, "Both requests reached the same child");
        scheduler.request_shutdown();
        await([&] { return scheduler.shutdown_complete(); });
    }
}

// 10. Output validation: oversize text, oversized line and invalid UTF-8.
void test_output_validation(const std::filesystem::path& child, const std::filesystem::path& root) {
    struct Case {
        const char* mode;
        TranslationStatus status;
    };
    const Case cases[] = {
        {"oversize", TranslationStatus::invalid_output},
        {"overflow", TranslationStatus::output_limit},
        {"invalid_utf8", TranslationStatus::invalid_output},
    };
    for (const auto& item : cases) {
        const auto directory = root / item.mode;
        std::filesystem::create_directories(directory);
        const auto config = write_config(directory, item.mode);
        auto control = std::make_shared<Control>();
        TranslationScheduler scheduler([options = provider_options(child, config), control] {
            return std::make_unique<RecordingProvider>(options, control);
        }, scheduler_options());
        scheduler.configure(7, 11);
        check(scheduler.submit(observation(1, 0, "Output bound probe.")), "Submission admitted");
        const DWORD poisoned_pid = read_pid(config);
        ChildWatch watch(poisoned_pid);
        CompletionLog completions;
        completions.await_entries(scheduler, 1);
        check(completions.entries[0].result.status == item.status, "Output bound typed");
        check(completions.entries[0].result.text_utf8.empty(), "Rejected output carries no text");
        check(watch.exited(), "Rejected output retired the child");
        check(scheduler.submit(observation(2, 0, "Second output bound probe.")), "Second submission admitted");
        completions.await_entries(scheduler, 2);
        check(completions.entries[1].result.status == item.status, "Restarted stream is bounded again");
        check(completions.entries[1].result.text_utf8.empty(), "Rejected output carries no text");
        check(read_pid(config) != poisoned_pid, "Rejection retired and restarted the child");
        scheduler.request_shutdown();
        await([&] { return scheduler.shutdown_complete(); });
    }
}

// 11. An orderly child exit after a reply is recovered by a restart.
void test_child_exit_restart(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "exit";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "exit_after_reply");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    check(scheduler.submit(observation(1, 0, "Orderly exit probe.")), "Submission admitted");
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.status == TranslationStatus::success, "Reply before exit succeeded");
    const DWORD exiting_pid = read_pid(config);
    ChildWatch watch(exiting_pid);
    check(watch.exited(), "Child exited orderly after replying");
    check(scheduler.submit(observation(2, 0, "Post-exit recovery line.")), "Post-exit submission admitted");
    completions.await_entries(scheduler, 2);
    check(completions.entries[1].result.status == TranslationStatus::success, "Exit recovered by restart");
    check(read_pid(config) != exiting_pid, "Restart spawned a new owned child");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 12. Repeated identical observations: no second billable request, no revival
// after invalidation; automatic admissions never enter confirmed history.
void test_equivalence_and_admission(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "equivalence";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "success");
    auto control = std::make_shared<Control>();
    auto options = scheduler_options();
    options.automatic_admission_enabled = true;
    TranslationScheduler scheduler([provider = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(provider, control);
    }, options);
    scheduler.configure(7, 11);
    const std::string repeated = "The same synthetic line repeats on screen.";
    check(scheduler.submit(observation(1, 0, repeated, TranslationAdmission::automatic_opt_in)),
        "First automatic admission accepted");
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.status == TranslationStatus::success, "Automatic request succeeded");
    check(!completions.entries[0].result.from_cache, "First admission was billable");
    check(read_count(config) == 1, "One billable request so far");
    // An identical observation that only refreshes age must not re-bill.
    check(scheduler.submit(observation(2, 0, repeated, TranslationAdmission::automatic_opt_in)),
        "Repeated identical observation admitted");
    completions.await_entries(scheduler, 2);
    check(completions.entries[1].result.from_cache, "Repeated observation served from the retained result");
    check(completions.entries[1].result.identity.sequence_id == 2, "Retained result rebound to the new identity");
    check(completions.entries[1].result.text_utf8 == fixture_turkish(), "Retained Turkish reused");
    check(read_count(config) == 1, "No second billable request");
    check(scheduler.equivalence_hits() == 1, "Equivalence hit counted");
    check(scheduler.confirmed_history_size() == 0, "Automatic OCR never entered confirmed history");
    // Short provisional text is not admitted.
    check(!scheduler.submit(observation(3, 0, "Hi", TranslationAdmission::automatic_opt_in)),
        "Provisional short text rejected");
    check(read_count(config) == 1, "Rejected admission sent no request");
    // A trusted clear invalidates: the same text re-bills instead of reviving.
    scheduler.clear_region();
    check(scheduler.submit(observation(4, 0, repeated, TranslationAdmission::automatic_opt_in)),
        "Post-clear admission accepted");
    completions.await_entries(scheduler, 3);
    check(!completions.entries[2].result.from_cache, "Invalidated result was not revived");
    check(read_count(config) == 2, "Post-clear request re-billed");
    // Automatic context stays out of the confirmed history: the next confirmed
    // source sees no automatic text in its context.
    check(scheduler.submit(observation(5, 0, "A confirmed line after automation.")), "Confirmed source admitted");
    completions.await_entries(scheduler, 4);
    check(completions.entries[3].result.sent_context_count == 0, "Automatic text never served as context");
    check(scheduler.confirmed_history_size() == 1, "Only the confirmed source is retained as history");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
    // Without the opt-in flag automatic admission is rejected outright.
    {
        auto control_off = std::make_shared<Control>();
        TranslationScheduler off([provider = provider_options(child, config), control_off] {
            return std::make_unique<RecordingProvider>(provider, control_off);
        }, scheduler_options());
        off.configure(7, 11);
        check(!off.submit(observation(1, 0, repeated, TranslationAdmission::automatic_opt_in)),
            "Automatic admission requires the explicit opt-in");
        check(read_count(config) == 3, "Opt-out sent no request");
        check(off.submit(observation(2, 0, "Confirmed source works without the opt-in.")),
            "Confirmed sources work without the opt-in");
        CompletionLog completions_off;
        completions_off.await_entries(off, 1);
        check(completions_off.entries[0].result.status == TranslationStatus::success, "Confirmed success");
        off.request_shutdown();
        await([&] { return off.shutdown_complete(); });
    }
}

// 13. A brief single observation: the admission window closes before display.
void test_brief_observation_expiry(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "expiry";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "success");
    auto control = std::make_shared<Control>();
    struct FakeClock {
        std::chrono::steady_clock::time_point value = std::chrono::steady_clock::now();
    };
    auto clock = std::make_shared<FakeClock>();
    auto options = scheduler_options();
    options.automatic_admission_enabled = true;
    options.now = [clock] { return clock->value; };
    TranslationScheduler scheduler([provider = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(provider, control);
    }, options);
    scheduler.configure(7, 11);
    check(scheduler.submit(observation(1, 0, "A brief synthetic subtitle.", TranslationAdmission::automatic_opt_in,
        clock->value)), "Fresh automatic admission accepted");
    await([&] { return scheduler.completion_ready(); });
    clock->value += std::chrono::milliseconds(4000); // Past the admission window.
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    const auto& expired = completions.entries[0].result;
    check(expired.status == TranslationStatus::expired, "Brief observation reported expired");
    check(expired.text_utf8.empty(), "Expired result never displays text");
    auto view = scheduler.region_state();
    check(view.text_utf8.empty() && view.status == TranslationStatus::expired, "View reports expiry");
    // A confirmed source of a still-visible observation is never age-gated.
    check(scheduler.submit(observation(2, 0, "A confirmed visible line.", TranslationAdmission::confirmed_source,
        clock->value - std::chrono::seconds(1))), "Confirmed submission admitted");
    completions.await_entries(scheduler, 2);
    check(completions.entries[1].result.status == TranslationStatus::success, "Confirmed intent beats age");
    view = scheduler.region_state();
    check(view.status == TranslationStatus::success && view.text_utf8 == fixture_turkish(),
        "Confirmed display remains fresh");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 14. Input rejections: no request is sent and confirmed rejections surface.
void test_input_rejections(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "rejections";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "success");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    check(!scheduler.submit(observation(1, 0, "")), "Empty source rejected");
    check(!scheduler.submit(observation(1, 0, "bad\x01control")), "Control character rejected");
    check(!scheduler.submit(observation(1, 0, std::string(9000, 'b'))), "Oversized source rejected");
    auto stale = observation(1, 0, "Stale identity line.");
    stale.identity.session_id = 9;
    check(!scheduler.submit(stale), "Foreign session rejected");
    check(scheduler.region_state().status == TranslationStatus::invalid_input, "Confirmed rejection surfaced");
    check(read_count(config) == 0, "Rejections sent no request");
    check(scheduler.submit(observation(5, 0, "The valid synthetic line.")), "Valid submission admitted");
    check(!scheduler.submit(observation(4, 0, "An older identity arrives late.")),
        "Older identity than the latest submit ignored");
    CompletionLog completions;
    completions.await_entries(scheduler, 1);
    check(completions.entries[0].result.status == TranslationStatus::success, "Only the valid request ran");
    check(read_count(config) == 1, "Only the valid request was billed");
    check(completions.entries[0].result.identity.sequence_id == 5, "Valid identity completed");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 15. A request line beyond the worker bound is typed and never sent.
void test_request_bound(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "request_bound";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "success");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    CompletionLog completions;
    for (std::uint64_t index = 1; index <= 4; ++index) {
        // Distinct large texts build four confirmed history entries.
        const std::string large(7000, static_cast<char>('a' + index));
        check(scheduler.submit(observation(index, 0, large)), "Large confirmed source admitted");
        completions.await_entries(scheduler, static_cast<std::size_t>(index));
    }
    const std::string large(7000, 'f');
    check(scheduler.submit(observation(5, 0, large)), "Line-busting submission admitted");
    completions.await_entries(scheduler, 5);
    check(completions.entries[4].result.status == TranslationStatus::input_too_long,
        "Request line bound typed as too long");
    check(read_count(config) == 4, "Line-busting request was never sent");
    check(completions.entries[4].result.text_utf8.empty(), "Typed bound carries no text");
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
}

// 16. Shutdown owns the child and leaves zero retained state.
void test_shutdown_ownership(const std::filesystem::path& child, const std::filesystem::path& root) {
    const auto directory = root / "shutdown";
    std::filesystem::create_directories(directory);
    const auto config = write_config(directory, "cancel_once");
    auto control = std::make_shared<Control>();
    TranslationScheduler scheduler([options = provider_options(child, config), control] {
        return std::make_unique<RecordingProvider>(options, control);
    }, scheduler_options());
    scheduler.configure(7, 11);
    check(scheduler.submit(observation(1, 0, "Shutdown probe line.")), "Hanging submission admitted");
    auto marker = config;
    marker.replace_extension(".once");
    await([&] { return std::filesystem::exists(marker); });
    const DWORD hung_pid = read_pid(config);
    ChildWatch watch(hung_pid);
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
    check(watch.exited(), "Owned child terminated on shutdown");
    check(scheduler.retained_bytes() == 0, "Zero retained state after shutdown");
    check(scheduler.confirmed_history_size() == 0, "History cleared on shutdown");
    check(!scheduler.has_work(), "No work remains after shutdown");
    check(!scheduler.completion_ready(), "No completion remains after shutdown");
}
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    const auto root = std::filesystem::temp_directory_path() /
        ("deepl-worker-test-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    try {
        const auto child = std::filesystem::absolute(argv[1]);
        test_construction(child, root);
        test_success_round_trip(child, root);
        test_confirmed_context_history(child, root);
        test_timeout_restart(child, root);
        test_blocked_write(child, root);
        test_cancellation_clear_restart(child, root);
        test_stale_discard_replacement(child, root);
        test_malformed_wrong_id(child, root);
        test_typed_provider_errors(child, root);
        test_output_validation(child, root);
        test_child_exit_restart(child, root);
        test_equivalence_and_admission(child, root);
        test_brief_observation_expiry(child, root);
        test_input_rejections(child, root);
        test_request_bound(child, root);
        test_shutdown_ownership(child, root);
        std::filesystem::remove_all(root);
        std::cout << "DeepL worker bridge tests passed; synthetic offline fixtures only\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
