#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {
bool write_all(HANDLE handle, const std::string& text) {
    std::size_t offset = 0;
    while (offset < text.size()) {
        DWORD written = 0;
        if (!WriteFile(handle, text.data() + offset,
                static_cast<DWORD>(text.size() - offset), &written, nullptr) || !written) { return false; }
        offset += written;
    }
    return true;
}
void pid_file(const std::filesystem::path& path) {
    std::ofstream stream(path);
    stream << GetCurrentProcessId() << '\n';
}
void signal(const std::wstring& name) {
    HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str());
    if (event) { SetEvent(event); CloseHandle(event); }
}
}
int main() {
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) { return 90; }
    std::vector<std::wstring> args(argv, argv + argc);
    LocalFree(argv);
    if (args.size() == 4 && args[1] == L"--descendant") {
        pid_file(args[2]);
        signal(args[3]);
        Sleep(INFINITE);
        return 91;
    }
    if (args.size() != 9 || args[1] != L"stdin" || args[2] != L"stdout" ||
        args[3] != L"--tessdata-dir" || args[5] != L"-l" || args[6] != L"eng" || args[7] != L"--psm") {
        return 92;
    }
    std::ifstream file(std::filesystem::path(args[4]) / L"eng.traineddata", std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(file)), {});
    if (bytes.size() % sizeof(wchar_t)) { return 90; }
    std::wstring wide(bytes.size() / sizeof(wchar_t), L'\0');
    memcpy(wide.data(), bytes.data(), bytes.size());
    std::wistringstream stream(wide);
    std::map<std::wstring, std::wstring> config;
    std::wstring line;
    while (std::getline(stream, line)) {
        const auto split = line.find(L'=');
        if (split != std::wstring::npos) { config[line.substr(0, split)] = line.substr(split + 1); }
    }
    if (args[8] != config[L"psm"]) { return 93; }
    pid_file(config[L"pid_file"]);
    const auto mode = config[L"mode"];
    if (mode == L"descendant" || mode == L"descendant_exit" || mode == L"descendant_success") {
        auto command = L"\"" + args[0] + L"\" --descendant \"" + config[L"descendant_pid"] + L"\" \"" + config[L"descendant_ready"] + L"\"";
        STARTUPINFOW startup{}; startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(args[0].c_str(), command.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) { return 94; }
        CloseHandle(process.hThread); CloseHandle(process.hProcess);
        HANDLE ready = OpenEventW(SYNCHRONIZE, FALSE, config[L"descendant_ready"].c_str());
        if (!ready || WaitForSingleObject(ready, 10000) != WAIT_OBJECT_0) { return 95; }
        CloseHandle(ready);
    }
    signal(config[L"ready"]);
    if (config[L"gated"] == L"1") {
        HANDLE release = OpenEventW(SYNCHRONIZE, FALSE, config[L"release"].c_str());
        if (!release || WaitForSingleObject(release, 15000) != WAIT_OBJECT_0) { return 95; }
        CloseHandle(release);
    }
    if (mode == L"early_zero") { return 0; }
    if (mode == L"nonzero") { write_all(GetStdHandle(STD_ERROR_HANDLE), "private diagnostic"); return 23; }
    if (mode == L"hung" || mode == L"descendant") { Sleep(INFINITE); }
    if (mode == L"descendant_exit") { return 0; }
    if (mode == L"stdout_overflow" || mode == L"stderr_overflow") {
        const auto output = GetStdHandle(mode == L"stdout_overflow" ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
        while (write_all(output, std::string(4096, 'x'))) {}
        Sleep(INFINITE);
    }
    if (mode == L"stderr_first") {
        if (!write_all(GetStdHandle(STD_ERROR_HANDLE), std::string(16384, 'x')) ||
            !write_all(GetStdHandle(STD_OUTPUT_HANDLE), std::string(65536, 'x'))) { return 99; }
    }
    std::string input;
    char buffer[4096]; DWORD count = 0;
    while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), buffer, sizeof(buffer), &count, nullptr) && count) {
        input.append(buffer, count);
        if (input.size() > 5 * 1024 * 1024) { return 96; }
    }
    const auto width = std::stoul(config[L"width"]), height = std::stoul(config[L"height"]);
    const auto header = "P5\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
    if (input.size() != header.size() + width * height || input.compare(0, header.size(), header) != 0) { return 97; }
    for (auto i = header.size(); i < input.size(); ++i) { if (input[i] != 42) { return 98; } }
    // Reading stdin to EOF guarantees the provider already issued its output
    // reads in an earlier pump iteration. The zero-byte write completes one of
    // those reads before the following nonempty write, making this deterministic.
    if (mode == L"zero_stdout" || mode == L"zero_stderr_overflow") {
        DWORD count = 0;
        if (!WriteFile(GetStdHandle(mode == L"zero_stdout" ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE),
                "", 0, &count, nullptr)) { return 99; }
    }
    if (mode == L"zero_stderr_overflow") {
        return write_all(GetStdHandle(STD_ERROR_HANDLE), std::string(16385, 'x')) ? 0 : 99;
    }
    if (mode == L"stderr_first") { return 0; }
    if (!config[L"inherited"].empty()) {
        const auto handle = reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(std::stoull(config[L"inherited"])));
        SetEvent(handle); // Parent checks its unrelated inheritable event stayed unsignalled.
    }
    if (mode == L"invalid_utf8") { write_all(GetStdHandle(STD_OUTPUT_HANDLE), std::string("\xc0\xaf", 2)); return 0; }
    if (mode == L"empty") { return 0; }
    if (mode == L"utf8") { return write_all(GetStdHandle(STD_OUTPUT_HANDLE), "\xc4\xb0\xc5\x9f\xc4\xb1\xc4\x9f\xc4\xb1") ? 0 : 99; }
    if (mode == L"stdout_exact" || mode == L"stdout_plus_one") {
        return write_all(GetStdHandle(STD_OUTPUT_HANDLE), std::string(65536 + (mode == L"stdout_plus_one"), 'x')) ? 0 : 99;
    }
    if (mode == L"stderr_exact" || mode == L"stderr_plus_one") {
        if (!write_all(GetStdHandle(STD_ERROR_HANDLE), std::string(16384 + (mode == L"stderr_plus_one"), 'x'))) { return 99; }
    }
    return write_all(GetStdHandle(STD_OUTPUT_HANDLE), "  fixture text\r\n") ? 0 : 99;
}
