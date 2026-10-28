#include "companion/windows/tesseract_cli_provider.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <utility>

namespace companion::windows {
namespace {
constexpr std::size_t chunk_size = 16 * 1024;
constexpr DWORD pipe_capacity = 4 * 1024;
constexpr std::size_t stdout_limit = 64 * 1024;
constexpr std::size_t stderr_limit = 16 * 1024;
class Handle {
public:
    Handle() = default;
    explicit Handle(HANDLE value) : value_(value) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}
    Handle& operator=(Handle&& other) noexcept { reset(std::exchange(other.value_, nullptr)); return *this; }
    HANDLE get() const { return value_; }
    explicit operator bool() const { return value_ && value_ != INVALID_HANDLE_VALUE; }
    void reset(HANDLE value = nullptr) { if (*this) { CloseHandle(value_); } value_ = value; }
private:
    HANDLE value_ = nullptr;
};
std::wstring quote(const std::wstring& value) {
    std::wstring result = L"\"";
    std::size_t slashes = 0;
    for (const auto c : value) {
        if (c == L'\\') { ++slashes; continue; }
        result.append(slashes * (c == L'"' ? 2 : 1), L'\\');
        if (c == L'"') { result += L'\\'; }
        result += c;
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    return result + L'"';
}
bool local_absolute_path(const std::filesystem::path& path) {
    const auto& value = path.native();
    if (!path.is_absolute() || value.size() < 3 || value[1] != L':' ||
        ((value[0] < L'A' || value[0] > L'Z') && (value[0] < L'a' || value[0] > L'z')) ||
        (value[2] != L'\\' && value[2] != L'/') || value.find(L'\0') != std::wstring::npos) { return false; }
    const std::wstring root{value[0], L':', L'\\'};
    const auto type = GetDriveTypeW(root.c_str());
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK || type == DRIVE_CDROM;
}
bool valid_utf8(const std::string& text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto a = static_cast<unsigned char>(text[i++]);
        if (a <= 0x7f) { continue; }
        unsigned count = 0, value = 0, minimum = 0;
        if (a >= 0xc2 && a <= 0xdf) { count = 1; value = a & 31; minimum = 0x80; }
        else if (a >= 0xe0 && a <= 0xef) { count = 2; value = a & 15; minimum = 0x800; }
        else if (a >= 0xf0 && a <= 0xf4) { count = 3; value = a & 7; minimum = 0x10000; }
        else { return false; }
        if (count > text.size() - i) { return false; }
        while (count--) {
            const auto b = static_cast<unsigned char>(text[i++]);
            if ((b & 0xc0) != 0x80) { return false; }
            value = (value << 6) | (b & 63);
        }
        if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) { return false; }
    }
    return true;
}
struct Pipe {
    Handle parent, child, event;
    OVERLAPPED operation{};
    std::array<unsigned char, chunk_size> buffer{};
    bool pending = false, closed = false;
    std::size_t transferred = 0;
};
bool make_pipe(Pipe& pipe, bool input) {
    std::array<unsigned char, 16> random{};
    if (BCryptGenRandom(nullptr, random.data(), static_cast<ULONG>(random.size()),
            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) { return false; }
    std::wstring name = L"\\\\.\\pipe\\companion-ocr-";
    constexpr wchar_t digits[] = L"0123456789abcdef";
    for (auto byte : random) { name += digits[byte >> 4]; name += digits[byte & 15]; }
    pipe.parent.reset(CreateNamedPipeW(name.c_str(), (input ? PIPE_ACCESS_OUTBOUND : PIPE_ACCESS_INBOUND) |
        FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, pipe_capacity, pipe_capacity, 0, nullptr));
    if (!pipe.parent) { return false; }
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    pipe.child.reset(CreateFileW(name.c_str(), input ? GENERIC_READ : GENERIC_WRITE,
        0, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!pipe.child) { return false; }
    pipe.event.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!pipe.event) { return false; }
    pipe.operation.hEvent = pipe.event.get();
    if (!ConnectNamedPipe(pipe.parent.get(), &pipe.operation)) {
        const auto error = GetLastError();
        if (error == ERROR_IO_PENDING) {
            // Defensive: our own client has already connected, so this path is
            // unexpected, but its OVERLAPPED still must be reaped before return.
            CancelIoEx(pipe.parent.get(), &pipe.operation);
            DWORD count = 0;
            GetOverlappedResult(pipe.parent.get(), &pipe.operation, &count, TRUE);
            return false;
        }
        if (error != ERROR_PIPE_CONNECTED) { return false; }
    }
    return true;
}
// Pending OVERLAPPED objects/buffers stay alive until the kernel acknowledges
// cancellation. These are local named-pipe operations, never remote device I/O.
void cancel_pipe(Pipe& pipe) {
    if (pipe.pending) {
        CancelIoEx(pipe.parent.get(), &pipe.operation);
        DWORD count = 0;
        GetOverlappedResult(pipe.parent.get(), &pipe.operation, &count, TRUE);
        pipe.pending = false;
    }
    pipe.parent.reset();
}
struct Invocation {
    Pipe input, output, diagnostic;
    Handle job, process, thread, stop_event;
    bool assigned = false;
    ~Invocation() {
        if (process) {
            if (assigned) { TerminateJobObject(job.get(), 1); }
            else { TerminateProcess(process.get(), 1); }
        }
        cancel_pipe(input); cancel_pipe(output); cancel_pipe(diagnostic);
        if (process) { WaitForSingleObject(process.get(), INFINITE); }
    }
};
struct Attributes {
    std::vector<unsigned char> bytes;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    ~Attributes() { if (list) { DeleteProcThreadAttributeList(list); } }
    bool initialize(HANDLE* handles) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        bytes.resize(size);
        auto candidate = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(bytes.data());
        if (!InitializeProcThreadAttributeList(candidate, 1, 0, &size)) { return false; }
        list = candidate;
        return UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            handles, 3 * sizeof(HANDLE), nullptr, nullptr) != FALSE;
    }
};
// Completes one operation or launches one bounded chunk. No synchronous parent
// pipe I/O and no helper thread can outlive this invocation.
bool pump(Pipe& pipe, bool writing, const std::string& header,
    std::span<const std::uint8_t> pixels, std::string& output, std::size_t limit,
    bool discard, bool& overflow) {
    if (pipe.closed) { return true; }
    DWORD count = 0;
    bool completed = false;
    if (pipe.pending) {
        if (!GetOverlappedResult(pipe.parent.get(), &pipe.operation, &count, FALSE)) {
            const auto error = GetLastError();
            if (error == ERROR_IO_INCOMPLETE) { return true; }
            pipe.pending = false;
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED || error == ERROR_NO_DATA) {
                pipe.closed = true; pipe.parent.reset(); return !writing || pipe.transferred == header.size() + pixels.size();
            }
            return false;
        }
        pipe.pending = false;
        completed = true;
    } else {
        ResetEvent(pipe.event.get());
        pipe.operation = {};
        pipe.operation.hEvent = pipe.event.get();
        BOOL ok;
        if (writing) {
            const auto total = header.size() + pixels.size();
            if (pipe.transferred == total) { pipe.closed = true; pipe.parent.reset(); return true; }
            const auto size = std::min(chunk_size, total - pipe.transferred);
            for (std::size_t i = 0; i < size; ++i) {
                const auto offset = pipe.transferred + i;
                pipe.buffer[i] = offset < header.size() ? static_cast<unsigned char>(header[offset]) : pixels[offset - header.size()];
            }
            ok = WriteFile(pipe.parent.get(), pipe.buffer.data(), static_cast<DWORD>(size), &count, &pipe.operation);
        } else {
            ok = ReadFile(pipe.parent.get(), pipe.buffer.data(), static_cast<DWORD>(pipe.buffer.size()), &count, &pipe.operation);
        }
        if (!ok) {
            const auto error = GetLastError();
            if (error == ERROR_IO_PENDING) { pipe.pending = true; return true; }
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED || error == ERROR_NO_DATA) {
                pipe.closed = true; pipe.parent.reset(); return !writing || pipe.transferred == header.size() + pixels.size();
            }
            return false;
        }
        completed = true;
    }
    if (completed) {
        if (count == 0) {
            // A peer's zero-byte WriteFile can complete a named-pipe read
            // successfully with zero bytes. Only a broken/disconnected pipe
            // establishes EOF; issue another read on the next iteration.
            return !writing;
        }
        if (!writing) {
            if (count > limit - pipe.transferred) { overflow = true; return true; }
            if (!discard) { output.append(reinterpret_cast<const char*>(pipe.buffer.data()), count); }
        }
        pipe.transferred += count;
    }
    return true;
}
}
TesseractCliProvider::TesseractCliProvider(TesseractCliOptions options) : options_(std::move(options)) {}
OcrResult TesseractCliProvider::recognize(const OcrInput& input, std::stop_token stop,
    std::chrono::steady_clock::time_point deadline) {
    const auto result = [&](OcrStatus status, std::string text = {}) { return OcrResult{input.identity, status, std::move(text)}; };
    try {
        if (stop.stop_requested()) { return result(OcrStatus::cancelled); }
        if (std::chrono::steady_clock::now() >= deadline) { return result(OcrStatus::timeout); }
        if (!input.image || input.width == 0 || input.height == 0 ||
            input.width > std::numeric_limits<std::size_t>::max() / input.height ||
            input.width * input.height != input.image->pixels().size() ||
            !local_absolute_path(options_.executable) || !local_absolute_path(options_.tessdata_directory) ||
            (options_.page_segmentation_mode != 6 && options_.page_segmentation_mode != 7 && options_.page_segmentation_mode != 11)) {
            return result(OcrStatus::invalid_input);
        }
        std::error_code error;
        if (!std::filesystem::is_regular_file(options_.executable, error) ||
            !std::filesystem::is_regular_file(options_.tessdata_directory / L"eng.traineddata", error)) {
            return result(OcrStatus::unavailable);
        }
        Invocation run;
        run.stop_event.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!run.stop_event) { return result(OcrStatus::process_failure); }
        // Callback only signals a kernel event: it cannot block the scheduler
        // mutex or access provider state. It dies before the event/Invocation.
        std::stop_callback stopped(stop, [&] { SetEvent(run.stop_event.get()); });
        if (!make_pipe(run.input, true) || !make_pipe(run.output, false) || !make_pipe(run.diagnostic, false)) {
            return result(OcrStatus::process_failure);
        }
        run.job.reset(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!run.job || !SetInformationJobObject(run.job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
            return result(OcrStatus::process_failure);
        }
        HANDLE inherited[] = {run.input.child.get(), run.output.child.get(), run.diagnostic.child.get()};
        Attributes attributes;
        if (!attributes.initialize(inherited)) { return result(OcrStatus::process_failure); }
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        startup.StartupInfo.wShowWindow = SW_HIDE;
        startup.StartupInfo.hStdInput = inherited[0]; startup.StartupInfo.hStdOutput = inherited[1]; startup.StartupInfo.hStdError = inherited[2];
        startup.lpAttributeList = attributes.list;
        auto command = quote(options_.executable.native()) + L" stdin stdout --tessdata-dir " +
            quote(options_.tessdata_directory.native()) + L" -l eng --psm " + std::to_wstring(options_.page_segmentation_mode);
        PROCESS_INFORMATION process{};
        if (stop.stop_requested()) { return result(OcrStatus::cancelled); }
        if (std::chrono::steady_clock::now() >= deadline) { return result(OcrStatus::timeout); }
        if (!CreateProcessW(options_.executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                &startup.StartupInfo, &process)) { return result(OcrStatus::process_failure); }
        run.process.reset(process.hProcess); run.thread.reset(process.hThread);
        run.input.child.reset(); run.output.child.reset(); run.diagnostic.child.reset();
        if (!AssignProcessToJobObject(run.job.get(), run.process.get())) { return result(OcrStatus::process_failure); }
        run.assigned = true;
        if (ResumeThread(run.thread.get()) == static_cast<DWORD>(-1)) { return result(OcrStatus::process_failure); }
        run.thread.reset();
        const auto header = "P5\n" + std::to_string(input.width) + " " + std::to_string(input.height) + "\n255\n";
        std::string output, unused;
        output.reserve(stdout_limit);
        bool exited = false;
        DWORD exit_code = STILL_ACTIVE;
        for (;;) {
            if (stop.stop_requested()) { return result(OcrStatus::cancelled); }
            if (std::chrono::steady_clock::now() >= deadline) { return result(OcrStatus::timeout); }
            bool overflow = false;
            if (!pump(run.input, true, header, input.image->pixels(), unused, 0, true, overflow) ||
                !pump(run.output, false, header, {}, output, stdout_limit, false, overflow) ||
                !pump(run.diagnostic, false, header, {}, unused, stderr_limit, true, overflow)) {
                return result(OcrStatus::process_failure);
            }
            if (overflow) { return result(OcrStatus::output_limit); }
            if (!exited && WaitForSingleObject(run.process.get(), 0) == WAIT_OBJECT_0) {
                exited = true;
                if (!GetExitCodeProcess(run.process.get(), &exit_code)) { return result(OcrStatus::process_failure); }
                // The root exited; kill descendants holding pipe handles so EOF
                // and cleanup never depend on their cooperation.
                if (!TerminateJobObject(run.job.get(), 1)) { return result(OcrStatus::process_failure); }
                if (!run.input.closed) {
                    cancel_pipe(run.input);
                    run.input.closed = true;
                    if (run.input.transferred != header.size() + input.image->pixels().size()) {
                        return result(OcrStatus::process_failure);
                    }
                }
            }
            if (exited && run.input.closed && run.output.closed && run.diagnostic.closed) {
                if (exit_code != 0 || run.input.transferred != header.size() + input.image->pixels().size()) {
                    return result(OcrStatus::process_failure);
                }
                if (!valid_utf8(output)) { return result(OcrStatus::invalid_output); }
                return result(OcrStatus::success, std::move(output));
            }
            HANDLE waits[5] = {run.stop_event.get()}; DWORD count = 1;
            bool can_progress = false;
            for (auto* pipe : {&run.input, &run.output, &run.diagnostic}) {
                if (pipe->pending) { waits[count++] = pipe->event.get(); }
                else if (!pipe->closed) { can_progress = true; }
            }
            if (!exited) { waits[count++] = run.process.get(); }
            if (!can_progress) {
                const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
                const auto milliseconds = static_cast<DWORD>(std::clamp<std::int64_t>(remaining.count(), 0, MAXDWORD - 1));
                if (WaitForMultipleObjects(count, waits, FALSE, milliseconds) == WAIT_FAILED) {
                    return result(OcrStatus::process_failure);
                }
            }
        }
    } catch (const std::bad_alloc&) { return result(OcrStatus::resource_limit); }
    catch (...) { return result(OcrStatus::process_failure); }
}
}
