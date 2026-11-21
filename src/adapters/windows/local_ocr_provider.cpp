#include "companion/windows/local_ocr_provider.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <sstream>
#include <utility>

namespace companion::windows {
namespace {
constexpr std::size_t chunk_size = 16 * 1024;
constexpr DWORD pipe_capacity = 4 * 1024;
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
std::int64_t elapsed_us(std::chrono::steady_clock::time_point begin,
                        std::chrono::steady_clock::time_point end) {
    return std::chrono::duration_cast<std::chrono::microseconds>(end-begin).count();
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
}
struct LocalOcrProvider::State {
    LocalOcrOptions options;
    Pipe input, output;
    Handle job, process, thread, diagnostic;
    bool assigned=false, ready=false;
    std::uint64_t request_id=0;
    std::chrono::steady_clock::time_point startup_deadline{};
    OcrStatus failure=OcrStatus::unavailable;
    LocalOcrStartupTiming startup{};
    LocalOcrStageTiming stage{};
    explicit State(LocalOcrOptions value) : options(std::move(value)) {}
    ~State() { close(); }
    void close() {
        ready=false;
        if(process) {
            if(assigned && job) TerminateJobObject(job.get(),1);
            else TerminateProcess(process.get(),1);
        }
        // Reap local overlapped I/O before releasing its buffers/OVERLAPPED.
        cancel_pipe(input); cancel_pipe(output);
        if(process) WaitForSingleObject(process.get(),3000);
        thread.reset(); process.reset(); diagnostic.reset(); job.reset(); assigned=false;
        input=Pipe{}; output=Pipe{};
    }
    bool transfer(Pipe& pipe, bool writing, void* bytes, std::size_t size,
                  std::stop_token stop, std::chrono::steady_clock::time_point deadline) {
        std::size_t offset=0;
        while(offset<size) {
            if(stop.stop_requested()) { failure=OcrStatus::cancelled; return false; }
            if(std::chrono::steady_clock::now()>=deadline) { failure=OcrStatus::timeout; return false; }
            ResetEvent(pipe.event.get()); pipe.operation={}; pipe.operation.hEvent=pipe.event.get();
            DWORD count=0;
            const auto amount=static_cast<DWORD>(std::min(chunk_size,size-offset));
            auto* data=static_cast<unsigned char*>(bytes)+offset;
            const auto ok=writing?WriteFile(pipe.parent.get(),data,amount,&count,&pipe.operation):
                ReadFile(pipe.parent.get(),data,amount,&count,&pipe.operation);
            if(!ok) {
                if(GetLastError()!=ERROR_IO_PENDING) { failure=OcrStatus::process_failure; return false; }
                pipe.pending=true;
                while(WaitForSingleObject(pipe.event.get(),10)!=WAIT_OBJECT_0) {
                    if(stop.stop_requested()) { failure=OcrStatus::cancelled; return false; }
                    if(std::chrono::steady_clock::now()>=deadline) { failure=OcrStatus::timeout; return false; }
                    if(WaitForSingleObject(process.get(),0)==WAIT_OBJECT_0) { failure=OcrStatus::process_failure; return false; }
                }
                pipe.pending=false;
                if(!GetOverlappedResult(pipe.parent.get(),&pipe.operation,&count,FALSE)) {
                    failure=OcrStatus::process_failure; return false;
                }
            }
            if(!count) { failure=OcrStatus::process_failure; return false; }
            offset+=count;
        }
        return true;
    }
    bool line(std::string& result, std::stop_token stop, std::chrono::steady_clock::time_point deadline) {
        result.clear();
        for(std::size_t i=0;i<96;++i) {
            char ch=0;
            if(!transfer(output,false,&ch,1,stop,deadline)) return false;
            if(ch=='\n') return true;
            if(ch<' ' || ch>126) { failure=OcrStatus::invalid_output; return false; }
            result+=ch;
        }
        failure=OcrStatus::output_limit; return false;
    }
    bool start(std::stop_token stop,std::chrono::steady_clock::time_point deadline) {
        close(); failure=OcrStatus::unavailable;
        if(stop.stop_requested()) {failure=OcrStatus::cancelled;return false;}
        if(std::chrono::steady_clock::now()>=deadline) {failure=OcrStatus::timeout;return false;}
        if(!local_absolute_path(options.python_executable) || !local_absolute_path(options.bootstrap) ||
           !local_absolute_path(options.configuration)) return false;
        // Isolate imports from ambient caches before the frozen bootstrap
        // starts. The prefix must be absent and -B keeps it that way.
        const auto bytecode_prefix=options.bootstrap.parent_path()/L".local-ocr-unused-bytecode";
        if (GetFileAttributesW(bytecode_prefix.c_str())!=INVALID_FILE_ATTRIBUTES ||
            GetLastError()!=ERROR_FILE_NOT_FOUND) return false;
        if(!make_pipe(input,true) || !make_pipe(output,false)) return false;
        SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
        diagnostic.reset(CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,nullptr));
        job.reset(CreateJobObjectW(nullptr,nullptr));
        if(!diagnostic || !job) return false;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_JOB_MEMORY;
        limits.BasicLimitInformation.ActiveProcessLimit=1;
        limits.JobMemoryLimit=512ULL*1024*1024;
        if(!SetInformationJobObject(job.get(),JobObjectExtendedLimitInformation,&limits,sizeof(limits))) return false;
        HANDLE inherited[]={input.child.get(),output.child.get(),diagnostic.get()};
        Attributes attributes; if(!attributes.initialize(inherited)) return false;
        STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);
        startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;
        startup.StartupInfo.wShowWindow=SW_HIDE;
        startup.StartupInfo.hStdInput=inherited[0];startup.StartupInfo.hStdOutput=inherited[1];startup.StartupInfo.hStdError=inherited[2];
        startup.lpAttributeList=attributes.list;
        auto command=quote(options.python_executable.native())+L" -I -S -B -X "+
            quote(L"pycache_prefix="+bytecode_prefix.native())+L" "+quote(options.bootstrap.native())+
            L" --config "+quote(options.configuration.native())+L" worker --config "+quote(options.configuration.native())+
            L" --index 0 --deadline 0 --serve";
        PROCESS_INFORMATION created{};
        if(!CreateProcessW(options.python_executable.c_str(),command.data(),nullptr,nullptr,TRUE,
            CREATE_SUSPENDED|CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&startup.StartupInfo,&created)) return false;
        process.reset(created.hProcess);thread.reset(created.hThread);
        input.child.reset();output.child.reset();diagnostic.reset();
        if(!AssignProcessToJobObject(job.get(),process.get())) return false;
        assigned=true;
        BOOL member=FALSE;
        if(!IsProcessInJob(process.get(),job.get(),&member) || !member || ResumeThread(thread.get())==static_cast<DWORD>(-1)) return false;
        thread.reset();
        startup_deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        return true;
    }
    bool await_ready(std::stop_token stop,std::chrono::steady_clock::time_point deadline) {
        deadline=std::min(deadline,startup_deadline);
        for(;;) {
            if(stop.stop_requested()) {failure=OcrStatus::cancelled;return false;}
            if(std::chrono::steady_clock::now()>=deadline) {failure=OcrStatus::timeout;return false;}
            DWORD available=0;
            if(!PeekNamedPipe(output.parent.get(),nullptr,0,nullptr,&available,nullptr)) {failure=OcrStatus::process_failure;return false;}
            if(available>=8) break;
            if(WaitForSingleObject(process.get(),10)==WAIT_OBJECT_0) {failure=OcrStatus::process_failure;return false;}
        }
        std::string header;
        if(!line(header,stop,deadline)) return false;
        if(header!="READY 1") {failure=OcrStatus::invalid_output;return false;}
        ready=true;return true;
    }
};
LocalOcrProvider::LocalOcrProvider(LocalOcrOptions options) : state_(std::make_unique<State>(std::move(options))) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    // Observation only; startup policy and cleanup behavior are unchanged.
    const auto begin=std::chrono::steady_clock::now();
    const bool started=state_->start({},deadline);
    state_->startup.process_start_us=elapsed_us(begin,std::chrono::steady_clock::now());
    ++state_->startup.attempts;
    if(started) {
        const auto ready_begin=std::chrono::steady_clock::now();
        const bool ready=state_->await_ready({},deadline);
        state_->startup.ready_us=elapsed_us(ready_begin,std::chrono::steady_clock::now());
        if(!ready) state_->close();
    } else state_->close();
}
LocalOcrProvider::~LocalOcrProvider()=default;
bool LocalOcrProvider::available() const noexcept {return state_->ready;}
LocalOcrStartupTiming LocalOcrProvider::startup_timing() const noexcept {return state_->startup;}
LocalOcrStageTiming LocalOcrProvider::last_request_timing() const noexcept {return state_->stage;}
OcrResult LocalOcrProvider::recognize(const OcrInput& input,std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) {
    auto result=[&](OcrStatus status,std::string text={}) { return OcrResult{input.identity,status,std::move(text)}; };
    // Observation only; request policy, deadlines and cleanup are unchanged.
    state_->stage={};
    if(stop.stop_requested()) return result(OcrStatus::cancelled);
    if(!input.image || !input.width || !input.height || input.width>1920 || input.height>1080 ||
       input.image->pixels().size()!=input.width*input.height) return result(OcrStatus::invalid_input);
    if(!state_->process) {
        const auto restart_begin=std::chrono::steady_clock::now();
        const bool started=state_->start(stop,deadline);
        state_->stage.restart_start_us=elapsed_us(restart_begin,std::chrono::steady_clock::now());
        state_->stage.restarted=true;
        state_->startup.process_start_us=state_->stage.restart_start_us;
        ++state_->startup.attempts;
        if(!started) { const auto status=state_->failure;state_->close();return result(status); }
    }
    if(!state_->ready) {
        const auto ready_begin=std::chrono::steady_clock::now();
        const bool ready=state_->await_ready(stop,deadline);
        state_->stage.restart_ready_us=elapsed_us(ready_begin,std::chrono::steady_clock::now());
        state_->startup.ready_us=state_->stage.restart_ready_us;
        if(!ready) {
            const auto status=state_->failure;
            // Before any request bytes are sent a caller timeout can leave the
            // bounded startup in progress for the next latest-frame request.
            if(status!=OcrStatus::timeout || std::chrono::steady_clock::now()>=state_->startup_deadline) state_->close();
            return result(status);
        }
    }
    const auto id=++state_->request_id;
    auto header=std::to_string(id)+" "+std::to_string(input.width)+" "+std::to_string(input.height)+" "+
        std::to_string(input.image->pixels().size())+"\n";
    const auto write_begin=std::chrono::steady_clock::now();
    const bool wrote=state_->transfer(state_->input,true,header.data(),header.size(),stop,deadline) &&
       state_->transfer(state_->input,true,const_cast<std::uint8_t*>(input.image->pixels().data()),input.image->pixels().size(),stop,deadline);
    state_->stage.write_us=elapsed_us(write_begin,std::chrono::steady_clock::now());
    if(!wrote) { const auto status=state_->failure;state_->close();return result(status); }
    const auto reply_begin=std::chrono::steady_clock::now();
    const bool replied=state_->line(header,stop,deadline);
    state_->stage.reply_wait_us=elapsed_us(reply_begin,std::chrono::steady_clock::now());
    if(!replied) { const auto status=state_->failure;state_->close();return result(status); }
    std::uint64_t response_id=0;unsigned status=0;std::size_t size=0;std::string extra;
    std::istringstream parsed(header);
    if(!(parsed>>response_id>>status>>size) || (parsed>>extra) || response_id!=id || status>5 || size>16384 || (status && size)) {
        state_->close();return result(OcrStatus::invalid_output);
    }
    std::string text(size,'\0');
    if(size) {
        const auto read_begin=std::chrono::steady_clock::now();
        const bool read=state_->transfer(state_->output,false,text.data(),text.size(),stop,deadline);
        state_->stage.read_us=elapsed_us(read_begin,std::chrono::steady_clock::now());
        if(!read) { const auto failed=state_->failure;state_->close();return result(failed); }
    }
    if(stop.stop_requested()) { state_->close();return result(OcrStatus::cancelled); }
    if(std::chrono::steady_clock::now()>=deadline) { state_->close();return result(OcrStatus::timeout); }
    if(text.find('\0')!=std::string::npos || !valid_utf8(text)) { state_->close();return result(OcrStatus::invalid_output); }
    constexpr OcrStatus statuses[]={OcrStatus::success,OcrStatus::invalid_input,OcrStatus::process_failure,
        OcrStatus::timeout,OcrStatus::output_limit,OcrStatus::resource_limit};
    return result(statuses[status],status?std::string{}:std::move(text));
}
}
