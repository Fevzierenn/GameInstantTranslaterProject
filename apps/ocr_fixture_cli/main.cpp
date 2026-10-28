#include <windows.h>
#include <shellapi.h>
#include "companion/windows/tesseract_cli_provider.hpp"
#include <algorithm>
#include <atomic>
#include <cwchar>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
using namespace companion;
using namespace companion::windows;
using Clock = std::chrono::steady_clock;
std::atomic<bool> interrupted{false};

BOOL WINAPI console_control(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) { return FALSE; }
    interrupted.store(true, std::memory_order_relaxed);
    return TRUE;
}

void help() {
    std::cout << "Usage: ocr_fixture_cli --run --executable <absolute-local-exe> --tessdata <absolute-local-directory>\n"
        "Runs offscreen generated English line (PSM 7), block (PSM 6), and blank (PSM 6) fixtures.\n"
        "Requires a separately verified Tesseract bundle and eng.traineddata. No engine discovery or installation.\n"
        "No desktop capture, window, image export, or recognized-text logging.\n"
        "recognize_ms measures the provider invocation including child startup/cleanup; it is not end-to-end latency.\n"
        "Exact fixture matches establish controlled integration only, not general OCR accuracy.\n"
        "--help never starts the engine. Ctrl+C requests cooperative cancellation.\n";
}

struct Arguments {
    int count = 0;
    LPWSTR* values = nullptr;
    Arguments() : values(CommandLineToArgvW(GetCommandLineW(), &count)) {}
    ~Arguments() { if (values) { LocalFree(values); } }
    Arguments(const Arguments&) = delete;
    Arguments& operator=(const Arguments&) = delete;
};

bool absolute_local_path(const std::filesystem::path& path) {
    const auto& value = path.native();
    return path.is_absolute() && value.size() >= 3 && value[1] == L':' &&
        ((value[0] >= L'A' && value[0] <= L'Z') || (value[0] >= L'a' && value[0] <= L'z')) &&
        (value[2] == L'\\' || value[2] == L'/');
}

// Only a compatible memory DC and a top-down DIB are used. No screen DC, window,
// capture API, file or installed font is created. GDI ownership stays here.
class Surface final {
public:
    ~Surface() {
        if (old_font_) { SelectObject(dc_, old_font_); }
        if (old_bitmap_) { SelectObject(dc_, old_bitmap_); }
        if (font_) { DeleteObject(font_); }
        if (bitmap_) { DeleteObject(bitmap_); }
        if (dc_) { DeleteDC(dc_); }
    }
    Surface() = default;
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    void initialize(int width, int height) {
        width_ = width; height_ = height;
        dc_ = CreateCompatibleDC(nullptr);
        require(dc_ != nullptr);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &pixels_, nullptr, 0);
        require(bitmap_ != nullptr && pixels_ != nullptr);
        old_bitmap_ = SelectObject(dc_, bitmap_);
        require(old_bitmap_ != nullptr && old_bitmap_ != HGDI_ERROR);
        std::fill_n(static_cast<std::byte*>(pixels_), byte_count(), std::byte{255});
        font_ = CreateFontW(-48, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Arial");
        require(font_ != nullptr);
        old_font_ = SelectObject(dc_, font_);
        require(old_font_ != nullptr && old_font_ != HGDI_ERROR);
        wchar_t face[64]{};
        require(GetTextFaceW(dc_, 64, face) != 0 && _wcsicmp(face, L"Arial") == 0);
        require(SetBkMode(dc_, OPAQUE) != 0);
        require(SetBkColor(dc_, RGB(255, 255, 255)) != CLR_INVALID);
        require(SetTextColor(dc_, RGB(0, 0, 0)) != CLR_INVALID);
    }
    void line(std::wstring_view text, int y) {
        SIZE extent{};
        require(GetTextExtentPoint32W(dc_, text.data(), static_cast<int>(text.size()), &extent) != 0);
        require(extent.cx > 0 && extent.cy > 0 && extent.cx <= width_ - 80 && y + extent.cy <= height_ - 40);
        require(TextOutW(dc_, 40, y, text.data(), static_cast<int>(text.size())) != 0);
    }
    FramePtr frame(bool expect_ink) {
        require(GdiFlush() != 0);
        const auto pixels = std::span(static_cast<const std::byte*>(pixels_), byte_count());
        std::size_t ink_pixels = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            if (pixels[i] != std::byte{255} || pixels[i + 1] != std::byte{255} || pixels[i + 2] != std::byte{255}) {
                ++ink_pixels;
            }
        }
        require(expect_ink ? ink_pixels > 100 : ink_pixels == 0);
        return Frame::copy({1, 1, Clock::now(), static_cast<std::size_t>(width_),
            static_cast<std::size_t>(height_), static_cast<std::size_t>(width_) * 4,
            PixelFormat::bgra8, ColorSpace::srgb_sdr, {}}, pixels);
    }
private:
    static void require(bool value) { if (!value) { throw std::runtime_error("fixture_setup_failed"); } }
    std::size_t byte_count() const { return static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4; }
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HFONT font_ = nullptr;
    HGDIOBJ old_bitmap_ = nullptr, old_font_ = nullptr;
    void* pixels_ = nullptr;
    int width_ = 0, height_ = 0;
};

struct Fixture {
    const char* name;
    unsigned psm;
    std::wstring_view first, second;
    std::string_view expected;
};
struct Timing {
    std::atomic<std::int64_t> microseconds{-1};
};

// The scheduler constructs, invokes and destroys this wrapper and its adapter
// on its single worker. Only a duration crosses this extra shared channel.
class TimedProvider final : public OcrProvider {
public:
    TimedProvider(TesseractCliOptions options, std::shared_ptr<Timing> timing)
        : provider_(std::move(options)), timing_(std::move(timing)) {}
    OcrResult recognize(const OcrInput& input, std::stop_token stop, Clock::time_point deadline) override {
        const auto started = Clock::now();
        auto result = provider_.recognize(input, stop, deadline);
        timing_->microseconds.store(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started).count());
        return result;
    }
private:
    TesseractCliProvider provider_;
    std::shared_ptr<Timing> timing_;
};

class Shutdown final {
public:
    explicit Shutdown(OcrScheduler& scheduler) : scheduler_(scheduler) {}
    ~Shutdown() {
        scheduler_.request_shutdown();
        // Child deadline/cancellation/cleanup bounds belong to the Windows
        // adapter. Keep the owner responsive until its worker releases state.
        while (!scheduler_.shutdown_complete()) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
    }
    Shutdown(const Shutdown&) = delete;
    Shutdown& operator=(const Shutdown&) = delete;
private:
    OcrScheduler& scheduler_;
};

const char* status_name(OcrStatus status) {
    switch (status) {
    case OcrStatus::success: return "success";
    case OcrStatus::cancelled: return "cancelled";
    case OcrStatus::timeout: return "timeout";
    case OcrStatus::unavailable: return "unavailable";
    case OcrStatus::invalid_input: return "invalid_input";
    case OcrStatus::invalid_output: return "invalid_output";
    case OcrStatus::output_limit: return "output_limit";
    case OcrStatus::process_failure: return "process_failure";
    case OcrStatus::resource_limit: return "resource_limit";
    case OcrStatus::expired: return "expired";
    }
    return "unknown";
}

bool run_fixture(const Fixture& fixture, TesseractCliOptions options) {
    Surface surface;
    surface.initialize(1000, 240);
    if (!fixture.first.empty()) { surface.line(fixture.first, 40); }
    if (!fixture.second.empty()) { surface.line(fixture.second, 112); }
    auto crop = surface.frame(!fixture.expected.empty());
    options.page_segmentation_mode = fixture.psm;
    auto timing = std::make_shared<Timing>();
    OcrScheduler scheduler([options, timing] { return std::make_unique<TimedProvider>(options, timing); });
    Shutdown shutdown(scheduler);
    scheduler.configure(1, 1, 1);
    scheduler.submit({RegionUpdate{0, 1, {0, 0, 1000, 240}, std::move(crop)}});
    const auto watchdog = Clock::now() + std::chrono::seconds(8);
    std::optional<OcrCompletion> completion;
    // Admission failures are terminal owner-thread states, not worker mailbox
    // completions. Report their typed status immediately without awaiting OCR.
    const auto admitted = scheduler.region_state(0);
    if (admitted.phase == OcrPhase::terminal && admitted.status) {
        completion = OcrCompletion{{admitted.identity, *admitted.status, {}}, false};
    }
    while (!completion && !interrupted.load(std::memory_order_relaxed) && Clock::now() < watchdog) {
        completion = scheduler.poll();
        if (completion) { break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (!completion) {
        std::cout << "fixture=" << fixture.name << " psm=" << fixture.psm << " status="
            << (interrupted.load(std::memory_order_relaxed) ? "interrupted" : "owner_watchdog") << " exact_match=0\n";
        return false;
    }
    // poll() already validates UTF-8, normalizes line endings and trims only
    // surrounding ASCII whitespace. Never print recognized text or diagnostics.
    const auto& result = completion->result;
    const bool match = result.status == OcrStatus::success && result.text_utf8 == fixture.expected;
    const auto microseconds = timing->microseconds.load();
    std::cout << "fixture=" << fixture.name << " psm=" << fixture.psm << " status=" << status_name(result.status)
        << " normalized_bytes=" << result.text_utf8.size() << " exact_match=" << (match ? 1 : 0)
        << " recognize_ms=";
    if (microseconds < 0) { std::cout << "not_invoked"; }
    else { std::cout << static_cast<double>(microseconds) / 1000.0; }
    std::cout << '\n';
    return match;
}
}

int main() {
    try {
        Arguments arguments;
        if (!arguments.values) { std::cerr << "Argument decoding failed\n"; return 2; }
        for (int i = 1; i < arguments.count; ++i) {
            if (std::wstring_view(arguments.values[i]) == L"--help") { help(); return 0; }
        }
        TesseractCliOptions options;
        bool run = false;
        for (int i = 1; i < arguments.count; ++i) {
            const std::wstring_view arg(arguments.values[i]);
            if (arg == L"--run" && !run) { run = true; }
            else if ((arg == L"--executable" && options.executable.empty()) ||
                (arg == L"--tessdata" && options.tessdata_directory.empty())) {
                if (++i == arguments.count || std::wstring_view(arguments.values[i]).starts_with(L"--")) {
                    std::cerr << "A path value is required\n"; return 2;
                }
                (arg == L"--executable" ? options.executable : options.tessdata_directory) = arguments.values[i];
            } else { std::cerr << "Unknown or repeated option\n"; return 2; }
        }
        if (!run || options.executable.empty() || options.tessdata_directory.empty()) {
            std::cerr << "Explicit --run, --executable and --tessdata are required\n"; return 2;
        }
        if (!absolute_local_path(options.executable) || !absolute_local_path(options.tessdata_directory)) {
            std::cerr << "Executable and tessdata paths must be absolute local paths\n"; return 2;
        }
        if (!SetConsoleCtrlHandler(console_control, TRUE)) {
            std::cerr << "Console cancellation setup failed\n"; return 1;
        }
        const Fixture fixtures[] = {
            {"line", 7, L"GAME TEXT READY", L"", "GAME TEXT READY"},
            {"block", 6, L"OPEN THE GATE", L"FOLLOW THE ROAD", "OPEN THE GATE\nFOLLOW THE ROAD"},
            {"blank", 6, L"", L"", ""}
        };
        unsigned passed = 0, attempted = 0;
        std::cout << "evidence=generated_offscreen_fixtures timing=provider_invocation_not_end_to_end\n";
        for (const auto& fixture : fixtures) {
            if (interrupted.load(std::memory_order_relaxed)) { break; }
            ++attempted;
            if (run_fixture(fixture, options)) { ++passed; }
        }
        std::cout << "attempted=" << attempted << " passed=" << passed << " total=3\n";
        return passed == 3 ? 0 : 1;
    } catch (...) {
        // Exceptions may contain private paths or system diagnostics.
        std::cerr << "Fixture setup or scheduler failed\n";
        return 1;
    }
}
