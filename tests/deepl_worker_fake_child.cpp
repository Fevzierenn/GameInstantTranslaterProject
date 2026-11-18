#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// Fake DeepL warm worker for offline adapter tests. It speaks the same
// newline-delimited request/response protocol as tools/deepl_translation_worker.py
// --serve, with the parent invoking it as: <exe> -I <bootstrap> <config> --serve.
// The config file stem selects the fixture behavior. All strings are synthetic
// fixtures; no credential, config or network access occurs.
namespace {
std::filesystem::path reply_file; // Fixture channel capturing the last reply for offline debugging.
bool write(const std::string& data) {
    if (!reply_file.empty()) {
        std::ofstream output(reply_file, std::ios::trunc);
        output << data;
    }
    std::size_t pos = 0;
    DWORD count = 0;
    while (pos < data.size()) {
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), data.data() + pos,
                static_cast<DWORD>(data.size() - pos), &count, nullptr) || !count) { return false; }
        pos += count;
    }
    return true;
}
bool read_byte(char& value) {
    DWORD count = 0;
    return ReadFile(GetStdHandle(STD_INPUT_HANDLE), &value, 1, &count, nullptr) && count == 1;
}
std::string sha256_hex(const std::string& data) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) { return {}; }
    std::string out;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                static_cast<ULONG>(data.size()), 0) == 0) {
            std::vector<unsigned char> digest(32);
            if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) == 0) {
                static constexpr char digits[] = "0123456789abcdef";
                for (const auto byte : digest) { out += digits[byte >> 4]; out += digits[byte & 15]; }
            }
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return out;
}
std::string json_escape(const std::string& text) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (const auto raw : text) {
        const auto c = static_cast<unsigned char>(raw);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) { out += "\\u00"; out += digits[c >> 4]; out += digits[c & 15]; }
            else { out += static_cast<char>(c); }
        }
    }
    return out;
}
std::string json_string(const std::string& text) { return "\"" + json_escape(text) + "\""; }
std::string json_string_list(const std::vector<std::string>& items) {
    std::string out = "[";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) { out += ','; }
        out += json_string(items[i]);
    }
    return out + "]";
}
// Extracts the JSON string value following `marker`, honoring escapes.
bool extract_string(const std::string& line, const std::string& marker, std::string& out) {
    const auto position = line.find(marker);
    if (position == std::string::npos) { return false; }
    std::size_t index = position + marker.size();
    out.clear();
    while (index < line.size()) {
        const auto c = static_cast<unsigned char>(line[index++]);
        if (c == '"') { return true; }
        if (c != '\\') { out += static_cast<char>(c); continue; }
        if (index >= line.size()) { return false; }
        const auto escape = static_cast<unsigned char>(line[index++]);
        switch (escape) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        default: return false; // Fixtures never emit other escapes.
        }
    }
    return false;
}
std::size_t count_marker(const std::string& line, const std::string& marker) {
    std::size_t total = 0;
    for (auto position = line.find(marker); position != std::string::npos;
            position = line.find(marker, position + marker.size())) { ++total; }
    return total;
}
std::string mutated_binding(const std::string& binding) {
    std::string value = binding;
    if (!value.empty()) { value.back() = value.back() == '0' ? '1' : '0'; }
    return value;
}
}

int main() {
    int argc = 0;
    auto* raw = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!raw || argc < 5 || std::wstring(raw[1]) != L"-I" || std::wstring(raw[4]) != L"--serve") {
        if (raw) { LocalFree(raw); }
        return 1;
    }
    const std::filesystem::path config = raw[3];
    LocalFree(raw);
    if (config.empty()) { return 1; }
    const auto mode = config.stem().string();
    auto pid_file = config;
    pid_file.replace_extension(".pid");
    reply_file = config;
    reply_file.replace_extension(".lastrsp");
    { std::ofstream output(pid_file, std::ios::trunc); output << GetCurrentProcessId(); }
    if (mode == "early_exit") { return 0; }
    if (mode == "blocked") { Sleep(INFINITE); return 0; }
    // The synthetic Turkish fixture; invented for these tests only.
    const std::string fixture = "Merhaba d\xC3\xBCnya, macera ba\xC5\x9Fl\xC4\xB1yor.\n"
        "\xC4\xB0kinci sat\xC4\xB1r burada; \xC5\x9F" "ehir g\xC3\xBCvendeyiz.";
    for (unsigned long requests = 0;;) {
        std::string line;
        char ch = 0;
        for (;;) {
            if (!read_byte(ch)) { return 0; } // Pipe closed: orderly exit.
            if (ch == '\n') { break; }
            line += ch;
            if (line.size() > 32768 + 1) { return 2; }
        }
        if (line.empty()) { continue; }
        ++requests;
        auto count_file = config;
        count_file.replace_extension(".count");
        { std::ofstream output(count_file, std::ios::trunc); output << requests; }
        auto request_file = config;
        request_file.replace_extension(".lastreq");
        { std::ofstream output(request_file, std::ios::trunc); output << line; }
        if (mode == "stall") { Sleep(INFINITE); return 0; }
        if (mode == "cancel_once") {
            auto marker = config;
            marker.replace_extension(".once");
            if (!std::filesystem::exists(marker)) {
                { std::ofstream output(marker, std::ios::trunc); output << "fixture"; }
                Sleep(INFINITE);
                return 0;
            }
        }
        if (mode == "malformed") {
            if (!write("this is not json {\n")) { return 0; }
            continue;
        }
        if (mode == "overflow") {
            if (!write(std::string(70000, 'x') + "\n")) { return 0; }
            continue;
        }
        // Canonical request shape: the context array precedes the top-level
        // fields, so the first n source_text values are the context entries.
        const auto sample_markers = count_marker(line, "\"sample_id\":\"");
        const auto context_count = sample_markers == 0 ? 0 : sample_markers - 1;
        std::vector<std::string> context_texts;
        {
            auto position = line.find("\"source_text\":\"");
            for (std::size_t i = 0; i < context_count && position != std::string::npos; ++i) {
                std::string text;
                if (!extract_string(line.substr(position), "\"source_text\":\"", text)) { break; }
                context_texts.push_back(text);
                position = line.find("\"source_text\":\"", position + 1);
            }
        }
        std::string binding, fingerprint;
        if (!extract_string(line, "\"binding\":\"", binding) ||
            !extract_string(line, "\"provider_fingerprint\":\"", fingerprint)) { return 2; }
        if (mode == "wrong_id") { binding = mutated_binding(binding); }
        const std::string sent_digest = sha256_hex(json_string_list(context_texts));
        // Sorted canonical form: binding, provider_fingerprint,
        // sent_context_count, sent_context_sha256.
        const std::string request_fingerprint = sha256_hex("{\"binding\":" + json_string(binding) +
            ",\"provider_fingerprint\":" + json_string(fingerprint) + ",\"sent_context_count\":" +
            std::to_string(context_count) + ",\"sent_context_sha256\":" + json_string(sent_digest) + "}");
        if (mode == "invalid_utf8") {
            const std::string bad = "ge\xC3\xA7" "ersiz\xFF" "yan\xC4\xB1t";
            if (!write("{\"schema_version\":1,\"binding\":" + json_string(binding) +
                ",\"provider_fingerprint\":" + json_string(fingerprint) +
                ",\"context_capable\":true,\"context_used\":" +
                std::string(context_count ? "true" : "false") +
                ",\"sent_context_sha256\":" + json_string(sent_digest) +
                ",\"sent_context_count\":" + std::to_string(context_count) +
                ",\"request_fingerprint\":" + json_string(request_fingerprint) +
                ",\"status\":\"ok\",\"translation_text\":" + json_string(bad) +
                ",\"model_type_used\":\"quality_optimized\",\"model_type_requested\":\"quality_optimized\"}\n")) {
                return 0;
            }
            continue;
        }
        if (mode == "oversize") {
            const std::string big(17000, 'x');
            if (!write("{\"schema_version\":1,\"binding\":" + json_string(binding) +
                ",\"provider_fingerprint\":" + json_string(fingerprint) +
                ",\"context_capable\":true,\"context_used\":" + std::string(context_count ? "true" : "false") +
                ",\"sent_context_sha256\":" + json_string(sent_digest) +
                ",\"sent_context_count\":" + std::to_string(context_count) +
                ",\"request_fingerprint\":" + json_string(request_fingerprint) +
                ",\"status\":\"ok\",\"translation_text\":" + json_string(big) +
                ",\"model_type_used\":\"quality_optimized\",\"model_type_requested\":\"quality_optimized\"}\n")) {
                return 0;
            }
            continue;
        }
        std::string reply = "{\"schema_version\":1,\"binding\":" + json_string(binding) +
            ",\"provider\":\"deepl\",\"provider_kind\":\"deepl\",\"provider_fingerprint\":" +
            json_string(fingerprint) + ",\"context_capable\":true";
        auto done_marker = config;
        done_marker.replace_extension(".done");
        const bool typed_error_mode =
            mode == "missing_key" || mode == "quota" || mode == "rate" || mode == "auth";
        if (typed_error_mode && !std::filesystem::exists(done_marker)) {
            // One typed provider error; later requests succeed on the warm child.
            { std::ofstream output(done_marker, std::ios::trunc); output << "fixture"; }
            reply += ",\"context_used\":false,\"sent_context_sha256\":" + json_string(sent_digest) +
                ",\"sent_context_count\":" + std::to_string(context_count) +
                ",\"request_fingerprint\":" + json_string(request_fingerprint) + ",\"status\":\"";
            if (mode == "missing_key") {
                reply += "credential_missing\"}";
            } else if (mode == "quota") {
                reply += "quota_exhausted\",\"http_status\":456,\"api_error_code\":\"quota_exceeded\"}";
            } else if (mode == "rate") {
                reply += "rate_limited\",\"http_status\":429}";
            } else {
                reply += "auth_failed\",\"http_status\":403}";
            }
        } else if (mode == "success" || mode == "wrong_id" || mode == "exit_after_reply" || mode == "cancel_once" ||
            typed_error_mode) {
            reply += ",\"context_used\":" + std::string(context_count ? "true" : "false") +
                ",\"sent_context_sha256\":" + json_string(sent_digest) +
                ",\"sent_context_count\":" + std::to_string(context_count) +
                ",\"request_fingerprint\":" + json_string(request_fingerprint) +
                ",\"status\":\"ok\",\"translation_text\":" + json_string(fixture) +
                ",\"model_type_used\":\"quality_optimized\",\"model_type_requested\":\"quality_optimized\""
                ",\"billed_characters\":42,\"inference_ms\":12}";
        } else {
            return 2; // Unknown fixture mode.
        }
        if (!write(reply + "\n")) { return 0; }
        if (mode == "exit_after_reply") { return 0; }
    }
}

