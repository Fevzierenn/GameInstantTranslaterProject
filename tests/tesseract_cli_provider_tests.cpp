#include <windows.h>
#include "companion/windows/tesseract_cli_provider.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>

using namespace companion;
using namespace companion::windows;
namespace {
void check(bool value, const char* message) { if (!value) { throw std::runtime_error(message); } }
template<class F> void await(F predicate) {
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!predicate()) {
        check(std::chrono::steady_clock::now() < limit, "Synchronization watchdog expired");
        std::this_thread::yield();
    }
}
struct Handle {
    HANDLE value{};
    explicit Handle(HANDLE handle = nullptr) : value(handle) {}
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) { CloseHandle(value); } }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
struct Fixture {
    std::filesystem::path directory, executable;
    std::wstring name;
    Handle ready, descendant_ready, release;
    Fixture(const std::filesystem::path& source, const std::wstring& mode, unsigned psm = 6,
        std::size_t width = 4, std::size_t height = 2, HANDLE inherited = nullptr, bool gated = false) {
        static std::atomic<unsigned> next{0};
        name = L"Local\\CompanionOcrTest_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(++next);
        directory = source.parent_path() / (L"OCR fixture spaces \u0130\u015f " + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(next.load()));
        std::filesystem::create_directories(directory);
        executable = directory / L"fake engine \u00e7.exe";
        std::filesystem::copy_file(source, executable, std::filesystem::copy_options::overwrite_existing);
        ready.value = CreateEventW(nullptr, TRUE, FALSE, (name + L"_ready").c_str());
        descendant_ready.value = CreateEventW(nullptr, TRUE, FALSE, (name + L"_descendant").c_str());
        release.value = CreateEventW(nullptr, TRUE, FALSE, (name + L"_release").c_str());
        check(ready.value && descendant_ready.value && release.value, "Create fixture events");
        const auto config = L"mode=" + mode + L"\npsm=" + std::to_wstring(psm) + L"\nready=" + name + L"_ready\npid_file=" +
            (directory / L"child.pid").wstring() + L"\ndescendant_pid=" + (directory / L"descendant.pid").wstring() +
            L"\ndescendant_ready=" + name + L"_descendant\nwidth=" + std::to_wstring(width) + L"\nheight=" +
            std::to_wstring(height) + L"\ninherited=" + std::to_wstring(reinterpret_cast<std::uintptr_t>(inherited)) +
            L"\ngated=" + (gated ? L"1" : L"0") + L"\nrelease=" + name + L"_release\n";
        std::ofstream model(directory / L"eng.traineddata", std::ios::binary);
        model.write(reinterpret_cast<const char*>(config.data()), static_cast<std::streamsize>(config.size() * sizeof(wchar_t)));
        check(model.good(), "Write synthetic model configuration");
    }
    ~Fixture() { std::error_code ignored; std::filesystem::remove_all(directory, ignored); }
    TesseractCliOptions options(unsigned psm = 6) const { return {executable, directory, psm}; }
    void wait_ready() { check(WaitForSingleObject(ready.value, 15000) == WAIT_OBJECT_0, "Child readiness watchdog"); }
    HANDLE process(const wchar_t* file = L"child.pid") const {
        DWORD pid = 0; std::ifstream input(directory / file); input >> pid;
        check(pid != 0, "Child process rendezvous PID");
        const auto handle = OpenProcess(SYNCHRONIZE, FALSE, pid);
        // A promptly exiting process can disappear before OpenProcess. Hung-child
        // tests call this after readiness while the child is still blocked.
        check(handle != nullptr, "Retain child process synchronization handle");
        return handle;
    }
};
struct Control {
    std::mutex mutex;
    std::optional<OcrResult> result;
    std::stop_source manual_stop;
    bool use_manual_stop = false;
    std::chrono::milliseconds deadline{10000};
    bool done() { std::lock_guard lock(mutex); return result.has_value(); }
    OcrResult take() { std::lock_guard lock(mutex); check(result.has_value(), "Provider result present"); return *result; }
};
// Retains the real scheduler-created immutable image contract. Only the wrapper
// chooses an invocation deadline/token; the production adapter has no test hooks.
class RecordingProvider final : public OcrProvider {
public:
    RecordingProvider(TesseractCliOptions options, std::shared_ptr<Control> control)
        : provider_(std::move(options)), control_(std::move(control)) {}
    OcrResult recognize(const OcrInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point) override {
        auto result = provider_.recognize(input, control_->use_manual_stop ? control_->manual_stop.get_token() : stop,
            std::chrono::steady_clock::now() + control_->deadline);
        { std::lock_guard lock(control_->mutex); control_->result = result; }
        return result;
    }
private:
    TesseractCliProvider provider_;
    std::shared_ptr<Control> control_;
};
void submit(OcrScheduler& scheduler, std::size_t width, std::size_t height) {
    const auto stride = width * 4 + 8;
    std::vector<std::byte> pixels(stride * height, std::byte{222});
    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            for (std::size_t c = 0; c < 3; ++c) { pixels[y * stride + x * 4 + c] = std::byte{42}; }
        }
    }
    auto crop = Frame::copy({7, 1, std::chrono::steady_clock::now(), width, height, stride,
        PixelFormat::bgra8, ColorSpace::srgb_sdr, {}}, pixels);
    std::vector<RegionUpdate> updates{{0, 11, {3, 5, width, height}, std::move(crop)}};
    scheduler.submit(std::move(updates));
}
void finish(OcrScheduler& scheduler) {
    scheduler.request_shutdown();
    await([&] { return scheduler.shutdown_complete(); });
    check(scheduler.image_bytes_in_use() == 0, "Shutdown releases grayscale allocation");
}
OcrResult run(TesseractCliOptions options, std::size_t width = 4, std::size_t height = 2) {
    auto control = std::make_shared<Control>();
    OcrScheduler scheduler([options, control] { return std::make_unique<RecordingProvider>(options, control); });
    scheduler.configure(7, 11, 1);
    submit(scheduler, width, height);
    await([&] { return control->done(); });
    const auto result = control->take();
    check(result.identity == OcrIdentity{7,11,1,1,0}, "Provider preserves complete identity");
    finish(scheduler);
    return result;
}
void basic_cases(const std::filesystem::path& child) {
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    Handle unrelated(CreateEventW(&security, TRUE, FALSE, nullptr));
    check(unrelated.value != nullptr, "Create unrelated inheritable event");
    for (unsigned psm : {6u, 7u, 11u}) {
        Fixture fixture(child, L"success", psm, 4, 2, unrelated.value);
        auto result = run(fixture.options(psm));
        check(result.status == OcrStatus::success && result.text_utf8 == "  fixture text\r\n", "Binary PGM, quoted Unicode paths, fixed English/PSM arguments");
        check(WaitForSingleObject(unrelated.value, 0) == WAIT_TIMEOUT, "Unrelated inheritable handle excluded");
    }
    for (const auto mode : {L"empty", L"utf8"}) {
        Fixture fixture(child, mode);
        auto options = fixture.options();
        options.tessdata_directory /= L""; // Exercise a quoted trailing separator.
        const auto result = run(options);
        check(result.status == OcrStatus::success, "Empty and valid multibyte UTF-8 output accepted");
        check(result.text_utf8 == (std::wstring(mode) == L"empty" ? "" : "\xc4\xb0\xc5\x9f\xc4\xb1\xc4\x9f\xc4\xb1"), "UTF-8 output bytes preserved");
    }
    struct Case { const wchar_t* mode; OcrStatus status; };
    for (const auto& item : {Case{L"nonzero", OcrStatus::process_failure},
        Case{L"zero_stdout", OcrStatus::success},
        Case{L"invalid_utf8", OcrStatus::invalid_output}, Case{L"stdout_exact", OcrStatus::success},
        Case{L"stdout_plus_one", OcrStatus::output_limit}, Case{L"stderr_exact", OcrStatus::success},
        Case{L"stderr_plus_one", OcrStatus::output_limit}}) {
        Fixture fixture(child, item.mode);
        const auto result = run(fixture.options());
        check(result.status == item.status, "Typed output/exit boundary status");
        if (item.status != OcrStatus::success) { check(result.text_utf8.empty(), "Failure never exposes output/diagnostics"); }
        if (std::wstring(item.mode) == L"stdout_exact") { check(result.text_utf8.size() == 65536, "Exact stdout byte limit accepted"); }
        if (std::wstring(item.mode) == L"zero_stdout") { check(result.text_utf8 == "  fixture text\r\n", "Zero-byte stdout write is not EOF"); }
    }
    Fixture fixture(child, L"success");
    auto options = fixture.options(); options.executable = fixture.directory / L"missing.exe";
    check(run(options).status == OcrStatus::unavailable, "Missing explicit executable");
    options = fixture.options(); options.page_segmentation_mode = 8;
    check(run(options).status == OcrStatus::invalid_input, "Unsupported PSM");
    options = fixture.options(); options.executable = L"relative.exe";
    check(run(options).status == OcrStatus::invalid_input, "Relative executable rejected");
    std::filesystem::remove(fixture.directory / L"eng.traineddata");
    check(run(fixture.options()).status == OcrStatus::unavailable, "Missing English model");
}
void blocked_cases(const std::filesystem::path& child) {
    // Each image exceeds stdin pipe capacity. Readiness is signalled before the
    // child deliberately stops reading, independently of any output activity.
    constexpr std::size_t width = 2048, height = 2048;
    for (const auto& mode : {L"stdout_overflow", L"stderr_overflow", L"zero_stderr_overflow", L"hung", L"cancel", L"shutdown", L"descendant", L"descendant_exit", L"descendant_success"}) {
        const std::wstring kind(mode);
        Fixture fixture(child, kind == L"cancel" || kind == L"shutdown" ? L"hung" : kind, 6, width, height, nullptr, true);
        auto control = std::make_shared<Control>();
        control->use_manual_stop = kind == L"cancel";
        if (kind == L"hung") { control->deadline = std::chrono::milliseconds(5000); }
        OcrScheduler scheduler([options = fixture.options(), control] { return std::make_unique<RecordingProvider>(options, control); });
        scheduler.configure(7, 11, 1); submit(scheduler, width, height);
        fixture.wait_ready();
        // A named release gate keeps every child alive until synchronization
        // handles are retained, including an intentionally early root exit.
        auto process = std::make_unique<Handle>(fixture.process());
        std::unique_ptr<Handle> descendant;
        if (kind == L"descendant" || kind == L"descendant_exit" || kind == L"descendant_success") {
            descendant = std::make_unique<Handle>(fixture.process(L"descendant.pid"));
        }
        check(SetEvent(fixture.release.value), "Release controlled child");
        if (kind == L"cancel") { control->manual_stop.request_stop(); }
        if (kind == L"shutdown" || kind == L"descendant") { scheduler.request_shutdown(); }
        await([&] { return control->done(); });
        const auto result = control->take();
        const auto expected = kind == L"hung" ? OcrStatus::timeout :
            (kind == L"cancel" || kind == L"shutdown" || kind == L"descendant") ? OcrStatus::cancelled :
            kind == L"descendant_exit" ? OcrStatus::process_failure :
            kind == L"descendant_success" ? OcrStatus::success : OcrStatus::output_limit;
        check(result.status == expected, "Blocked pipe cancellation/deadline/overflow status");
        if (kind == L"descendant_success") {
            check(result.text_utf8 == "  fixture text\r\n", "Root success drains text despite pipe-holding descendant");
        } else { check(result.text_utf8.empty(), "Blocked failure contains no child output"); }
        if (process) { check(WaitForSingleObject(process->value, 0) == WAIT_OBJECT_0, "Child terminated before recognize returns"); }
        if (descendant) { check(WaitForSingleObject(descendant->value, 10000) == WAIT_OBJECT_0, "Owned descendant terminated"); }
        finish(scheduler);
    }
    Fixture early(child, L"early_zero", 6, width, height);
    check(run(early.options(), width, height).status == OcrStatus::process_failure, "Zero exit before input consumed is failure");
    Fixture backpressure(child, L"stderr_first", 6, width, height);
    check(run(backpressure.options(), width, height).status == OcrStatus::success, "Drain stderr while feeding large stdin");
}
}
int main(int argc, char** argv) {
    try {
        check(argc == 2, "Expected fake-child executable path");
        const auto child = std::filesystem::absolute(argv[1]);
        basic_cases(child);
        blocked_cases(child);
        std::cout << "Controlled CLI process tests passed (synthetic child only)\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Controlled CLI process test failure: " << error.what() << '\n';
        return 1;
    }
}
