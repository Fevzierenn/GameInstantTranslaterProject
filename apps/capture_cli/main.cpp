#include "companion/windows/window_capture_source.hpp"
#include <windows.h>
#include <roapi.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>
namespace {
struct Target { DWORD pid; HWND window = nullptr; unsigned count = 0; HWND requested = nullptr; bool matched = false; };
BOOL CALLBACK enumerate(HWND window, LPARAM value) {
    auto& target = *reinterpret_cast<Target*>(value);
    DWORD pid = 0; GetWindowThreadProcessId(window, &pid);
    if (pid == target.pid && IsWindowVisible(window)) { target.window = window; ++target.count; if (window == target.requested) { target.matched = true; } }
    return TRUE;
}
struct Runtime {
    HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
    ~Runtime() { if (SUCCEEDED(result)) { RoUninitialize(); } }
};
struct Samples {
    std::vector<double> values;
    void add(double value) { if (values.size() < 4096) { values.push_back(value); } }
    void report(const char* name) {
        std::sort(values.begin(), values.end());
        if (!values.empty()) {
            std::cout << name << " samples=" << values.size() << " p50_us=" << values[(values.size() - 1) / 2]
                << " p95_us=" << values[(values.size() - 1) * 95 / 100] << '\n';
        }
    }
};
std::filesystem::path png_path(std::string_view input) {
    const auto root = std::filesystem::absolute("captures").lexically_normal();
    const auto result = std::filesystem::absolute(std::filesystem::path(input)).lexically_normal();
    if (result.extension() != ".png" || result.parent_path() != root) { throw std::invalid_argument("PNG must be directly inside captures/"); }
    return result;
}
}
int main(int argc, char** argv) {
    try {
        DWORD pid = 0;
        std::uintptr_t selected_hwnd = 0;
        double seconds = 5;
        std::filesystem::path output;
        bool have_pid = false, have_seconds = false, have_png = false, have_hwnd = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view flag(argv[i]);
            if (flag == "--help" && argc == 2) {
                std::cout << "capture_cli --pid <chiaki.exe PID> [--hwnd <decimal HWND>] [--seconds <positive, at most 60>] [--png captures/<file>.png]\n";
                return 0;
            }
            if (++i >= argc) { throw std::invalid_argument("Missing option value"); }
            const std::string_view value(argv[i]);
            if (flag == "--pid" && !have_pid) {
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), pid);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !pid) { throw std::invalid_argument("Invalid PID"); }
                have_pid = true;
            } else if (flag == "--hwnd" && !have_hwnd) {
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), selected_hwnd);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !selected_hwnd) { throw std::invalid_argument("Invalid HWND"); }
                have_hwnd = true;
            } else if (flag == "--seconds" && !have_seconds) {
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), seconds);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !std::isfinite(seconds) || seconds <= 0 || seconds > 60) {
                    throw std::invalid_argument("Seconds must be positive and at most 60");
                }
                have_seconds = true;
            } else if (flag == "--png" && !have_png) { output = png_path(value); have_png = true; }
            else { throw std::invalid_argument("Unknown or repeated option"); }
        }
        if (!have_pid) { throw std::invalid_argument("Explicit --pid is required"); }
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) { throw std::runtime_error("Target process unavailable"); }
        wchar_t path[32768]; DWORD length = 32768;
        const bool queried = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
        CloseHandle(process);
        if (!queried || _wcsicmp(std::filesystem::path(std::wstring(path, length)).filename().c_str(), L"chiaki.exe") != 0) {
            throw std::runtime_error("Target executable must be chiaki.exe");
        }
        Target target{pid, nullptr, 0, reinterpret_cast<HWND>(selected_hwnd)}; EnumWindows(enumerate, reinterpret_cast<LPARAM>(&target));
        std::cout << "target_pid=" << pid << " visible_window_count=" << target.count << '\n';
        if (have_hwnd) {
            if (!target.matched) { throw std::runtime_error("HWND is not a visible window of the verified target PID"); }
            target.window = target.requested;
        } else if (target.count != 1) { throw std::runtime_error("Expected one visible target window; supply --hwnd for explicit selection"); }
        std::cout << "target_hwnd=" << reinterpret_cast<std::uintptr_t>(target.window) << '\n';
        Runtime runtime;
        if (FAILED(runtime.result)) { throw std::runtime_error("WinRT apartment initialization failed"); }
        companion::windows::WindowCaptureSource source(reinterpret_cast<std::uintptr_t>(target.window), {}, pid);
        source.start();
        companion::FramePtr last;
        Samples poll, acquisition, gpu, copy;
        const auto begin = std::chrono::steady_clock::now();
        const auto end = begin + std::chrono::duration<double>(seconds);
        while (source.state() == companion::SourceState::running && std::chrono::steady_clock::now() < end) {
            if (auto frame = source.take_latest()) {
                last = std::move(frame);
                const auto& stats = source.statistics();
                poll.add(stats.last_poll_us); acquisition.add(stats.last_acquisition_us); gpu.add(stats.last_gpu_us); copy.add(stats.last_immutable_copy_us);
            }
            Sleep(5);
        }
        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        const auto error = source.error_info(); const auto stats = source.statistics();
        source.stop();
        std::cout << "observed_wgc_seconds=" << elapsed << " received=" << stats.received << " delivered=" << stats.delivered
            << " replaced=" << stats.replacements << " capacity_dropped=" << stats.capacity_drops << " resize_dropped=" << stats.resize_drops
            << " empty_polls=" << stats.empty_polls << " errors=" << stats.errors << " observed_wgc_fps=" << stats.received / elapsed << '\n';
        poll.report("whole_poll_including_gpu"); acquisition.report("acquisition_before_gpu_copy_map"); gpu.report("gpu_copy_map"); copy.report("immutable_copy");
        if (error.category != companion::SourceErrorCategory::none) {
            std::cerr << "capture_error_category=" << static_cast<int>(error.category) << " native_code=" << error.native_code << " native_stage=" << error.native_stage << '\n'; return 1;
        }
        if (!last) { throw std::runtime_error("No frame delivered"); }
        std::cout << "last_width=" << last->metadata().width << " last_height=" << last->metadata().height
            << " stride=" << last->metadata().stride << " timing_samples=first_4096_deliveries_max\n";
        if (!output.empty()) {
            const auto encode_begin = std::chrono::steady_clock::now();
            const auto png = companion::windows::encode_png(*last);
            const auto encode_end = std::chrono::steady_clock::now();
            std::filesystem::create_directories(output.parent_path());
            // Refuse overwrite; captures are local artifacts and require an explicit new filename.
            HANDLE file = CreateFileW(output.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) { throw std::runtime_error("Cannot create new PNG output"); }
            const auto disk_begin = std::chrono::steady_clock::now();
            DWORD written = 0;
            const bool saved = WriteFile(file, png.data(), static_cast<DWORD>(png.size()), &written, nullptr) && written == png.size();
            const bool closed = CloseHandle(file) != FALSE;
            const auto disk_end = std::chrono::steady_clock::now();
            if (!saved || !closed) { throw std::runtime_error("PNG disk write failed"); }
            std::cout << "png_bytes=" << png.size() << " encode_ms=" << std::chrono::duration<double, std::milli>(encode_end - encode_begin).count()
                << " disk_write_close_ms=" << std::chrono::duration<double, std::milli>(disk_end - disk_begin).count() << '\n';
        }
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
