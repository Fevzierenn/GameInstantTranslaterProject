#include "companion/windows/deepl_worker_provider.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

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
    return result + L"\"";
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
bool ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}
// Mirrors the worker's accepted text domain: valid UTF-8, trimmed, no carriage
// returns, no control characters except newline/tab, no DEL.
bool valid_source_text(const std::string& text) {
    if (text.empty() || !valid_utf8(text)) { return false; }
    if (ascii_space(static_cast<unsigned char>(text.front())) ||
        ascii_space(static_cast<unsigned char>(text.back()))) { return false; }
    for (const auto c : text) {
        const auto value = static_cast<unsigned char>(c);
        if (value == '\r' || value == 0x7f) { return false; }
        if (value < 0x20 && value != '\n' && value != '\t') { return false; }
    }
    return true;
}
bool allowlisted_model(const std::string& model) {
    return model == "quality_optimized" || model == "latency_optimized";
}
bool hex64(const std::string& value) {
    if (value.size() != 64) { return false; }
    for (const auto c : value) {
        const auto v = static_cast<unsigned char>(c);
        if (!((v >= '0' && v <= '9') || (v >= 'a' && v <= 'f'))) { return false; }
    }
    return true;
}

// Canonical JSON writer matching the worker's digest form: sorted keys,
// compact separators, raw UTF-8, Python-compatible string escaping.
std::string json_escape(const std::string& text) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(text.size() + 16);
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
            if (c < 0x20) {
                out += "\\u00";
                out += digits[c >> 4];
                out += digits[c & 15];
            } else { out += static_cast<char>(c); }
        }
    }
    return out;
}
std::string json_string(const std::string& text) { return "\"" + json_escape(text) + "\""; }
std::string json_int(std::int64_t value) { return std::to_string(value); }
struct JsonField {
    std::string key;
    std::string value; // Pre-serialized canonical value.
};
std::string json_object(std::vector<JsonField> fields) {
    // Call sites own key uniqueness; the worker rejects duplicates on parse.
    std::sort(fields.begin(), fields.end(), [](const JsonField& a, const JsonField& b) { return a.key < b.key; });
    std::string out = "{";
    bool first = true;
    for (auto& field : fields) {
        if (!first) { out += ','; }
        first = false;
        out += json_string(field.key);
        out += ':';
        out += field.value;
    }
    return out + "}";
}
std::string json_string_list(const std::vector<std::string>& items) {
    std::string out = "[";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) { out += ','; }
        out += json_string(items[i]);
    }
    return out + "]";
}
std::string sha256_hex(const std::string& data) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) { return {}; }
    std::string out;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                static_cast<ULONG>(data.size()), 0) == 0) {
            std::array<unsigned char, 32> digest{};
            if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) == 0) {
                static constexpr char digits[] = "0123456789abcdef";
                out.reserve(digest.size() * 2);
                for (const auto byte : digest) { out += digits[byte >> 4]; out += digits[byte & 15]; }
            }
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return out;
}
std::string request_uuid() {
    std::array<unsigned char, 16> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) { return {}; }
    bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0f) | 0x40); // Version 4.
    bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3f) | 0x80); // RFC 4122 variant.
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(36);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) { out += '-'; }
        out += digits[bytes[i] >> 4];
        out += digits[bytes[i] & 15];
    }
    return out;
}
// Stable observation provenance digest; binds the exact approved text.
std::string observation_digest(const std::string& text) {
    return sha256_hex("companion-observation-v1\n" + text);
}
TranslationStatus map_status(const std::string& status) {
    if (status == "credential_missing") { return TranslationStatus::credential_missing; }
    if (status == "credential_invalid") { return TranslationStatus::credential_invalid; }
    if (status == "auth_failed") { return TranslationStatus::auth_failed; }
    if (status == "rate_limited") { return TranslationStatus::rate_limited; }
    if (status == "quota_exhausted") { return TranslationStatus::quota_exhausted; }
    if (status == "provider_unavailable") { return TranslationStatus::provider_unavailable; }
    if (status == "provider_http_error") { return TranslationStatus::provider_http_error; }
    if (status == "unsupported_model_type") { return TranslationStatus::unsupported_model_type; }
    if (status == "input_too_long") { return TranslationStatus::input_too_long; }
    if (status == "request_timeout") { return TranslationStatus::request_timeout; }
    if (status == "network_error") { return TranslationStatus::network_error; }
    if (status == "tls_error") { return TranslationStatus::tls_error; }
    if (status == "http_response_bound") { return TranslationStatus::http_response_bound; }
    if (status == "invalid_argument") { return TranslationStatus::invalid_argument; }
    if (status == "endpoint_key_mismatch") { return TranslationStatus::endpoint_key_mismatch; }
    if (status == "invalid_output") { return TranslationStatus::invalid_output; }
    if (status == "protocol_error") { return TranslationStatus::protocol_error; }
    // Unknown codes degrade safely; no raw text crosses the boundary.
    return TranslationStatus::backend_error;
}

// Bounded strict response reader: one top-level object; scalars are recorded,
// nested values are structurally validated and ignored; duplicate keys, raw
// control characters, invalid UTF-8 and trailing data are rejected.
struct ResponseValue {
    enum class Kind { string, integer, boolean, other };
    Kind kind = Kind::other;
    std::string text;
    std::int64_t number = 0;
    bool flag = false;
};
struct ParsedResponse {
    std::vector<std::pair<std::string, ResponseValue>> fields;
    const ResponseValue* find(const char* key) const {
        for (const auto& field : fields) {
            if (field.first == key) { return &field.second; }
        }
        return nullptr;
    }
    bool get_string(const char* key, std::string& out) const {
        const auto* value = find(key);
        if (!value || value->kind != ResponseValue::Kind::string) { return false; }
        out = value->text;
        return true;
    }
    bool get_int(const char* key, std::int64_t& out) const {
        const auto* value = find(key);
        if (!value || value->kind != ResponseValue::Kind::integer) { return false; }
        out = value->number;
        return true;
    }
    bool get_bool(const char* key, bool& out) const {
        const auto* value = find(key);
        if (!value || value->kind != ResponseValue::Kind::boolean) { return false; }
        out = value->flag;
        return true;
    }
};
class ResponseParser {
public:
    explicit ResponseParser(const std::string& text) : text_(text) {}
    bool parse(ParsedResponse& out) {
        out = {};
        skip_space();
        if (!consume('{')) { return false; }
        skip_space();
        if (peek('}')) {
            advance();
            return at_end();
        }
        for (;;) {
            std::string key;
            skip_space();
            if (!parse_string(key)) { return false; }
            skip_space();
            if (!consume(':')) { return false; }
            skip_space();
            ResponseValue value;
            if (!parse_value(value, 0)) { return false; }
            if (out.find(key.c_str()) != nullptr) { return false; } // Duplicate key.
            out.fields.emplace_back(std::move(key), std::move(value));
            skip_space();
            if (peek(',')) { advance(); continue; }
            if (consume('}')) { break; }
            return false;
        }
        return at_end();
    }
private:
    const std::string& text_;
    std::size_t pos_ = 0;
    bool at_end() {
        skip_space();
        return pos_ == text_.size();
    }
    void skip_space() {
        while (pos_ < text_.size()) {
            const auto c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { ++pos_; continue; }
            break;
        }
    }
    bool peek(char c) { return pos_ < text_.size() && text_[pos_] == c; }
    void advance() { ++pos_; }
    bool consume(char c) {
        if (!peek(c)) { return false; }
        advance();
        return true;
    }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    void append_utf8(std::string& out, std::uint32_t code) {
        if (code <= 0x7f) {
            out += static_cast<char>(code);
        } else if (code <= 0x7ff) {
            out += static_cast<char>(0xc0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3f));
        } else if (code <= 0xffff) {
            out += static_cast<char>(0xe0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (code & 0x3f));
        } else {
            out += static_cast<char>(0xf0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (code & 0x3f));
        }
    }
    bool parse_hex4(std::uint32_t& out) {
        if (pos_ + 4 > text_.size()) { return false; }
        out = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const auto c = static_cast<unsigned char>(text_[pos_++]);
            std::uint32_t value = 0;
            if (c >= '0' && c <= '9') { value = static_cast<std::uint32_t>(c - '0'); }
            else if (c >= 'a' && c <= 'f') { value = static_cast<std::uint32_t>(c - 'a' + 10); }
            else if (c >= 'A' && c <= 'F') { value = static_cast<std::uint32_t>(c - 'A' + 10); }
            else { return false; }
            out = (out << 4) | value;
        }
        return true;
    }
    bool parse_string(std::string& out) {
        if (!consume('"')) { return false; }
        out.clear();
        for (;;) {
            if (pos_ >= text_.size()) { return false; }
            const auto c = static_cast<unsigned char>(text_[pos_]);
            if (c == '"') { advance(); return valid_utf8(out); }
            if (c == '\\') {
                advance();
                if (pos_ >= text_.size()) { return false; }
                const auto escape = static_cast<unsigned char>(text_[pos_++]);
                switch (escape) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    std::uint32_t code = 0;
                    if (!parse_hex4(code)) { return false; }
                    if (code >= 0xd800 && code <= 0xdbff) {
                        if (pos_ + 2 > text_.size() || text_[pos_] != '\\' || text_[pos_ + 1] != 'u') { return false; }
                        pos_ += 2;
                        std::uint32_t low = 0;
                        if (!parse_hex4(low) || low < 0xdc00 || low > 0xdfff) { return false; }
                        code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                    } else if (code >= 0xdc00 && code <= 0xdfff) {
                        return false; // Lone low surrogate.
                    }
                    append_utf8(out, code);
                    break;
                }
                default: return false;
                }
                continue;
            }
            if (c < 0x20) { return false; } // Raw control character.
            out += static_cast<char>(c);
            advance();
        }
    }
    bool parse_value(ResponseValue& value, unsigned depth) {
        if (depth > 8) { return false; }
        if (peek('{')) {
            advance();
            skip_space();
            if (consume('}')) { return true; }
            for (;;) {
                std::string ignored;
                skip_space();
                if (!parse_string(ignored)) { return false; }
                skip_space();
                if (!consume(':')) { return false; }
                skip_space();
                ResponseValue nested;
                if (!parse_value(nested, depth + 1)) { return false; }
                skip_space();
                if (peek(',')) { advance(); continue; }
                if (consume('}')) { return true; }
                return false;
            }
        }
        if (peek('[')) {
            advance();
            skip_space();
            if (consume(']')) { return true; }
            for (;;) {
                skip_space();
                ResponseValue nested;
                if (!parse_value(nested, depth + 1)) { return false; }
                skip_space();
                if (peek(',')) { advance(); continue; }
                if (consume(']')) { return true; }
                return false;
            }
        }
        if (peek('"')) {
            std::string text;
            if (!parse_string(text)) { return false; }
            value.kind = ResponseValue::Kind::string;
            value.text = std::move(text);
            return true;
        }
        if (text_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            value.kind = ResponseValue::Kind::boolean;
            value.flag = true;
            return true;
        }
        if (text_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            value.kind = ResponseValue::Kind::boolean;
            value.flag = false;
            return true;
        }
        if (text_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            return true; // Kind stays other; no field uses null.
        }
        if (peek('-') || (pos_ < text_.size() && digit(text_[pos_]))) {
            const auto begin = pos_;
            if (peek('-')) { advance(); }
            if (pos_ >= text_.size() || !digit(text_[pos_])) { return false; }
            while (pos_ < text_.size() && digit(text_[pos_])) { advance(); }
            bool integral = true;
            if (peek('.')) {
                integral = false;
                advance();
                while (pos_ < text_.size() && digit(text_[pos_])) { advance(); }
            }
            if (peek('e') || peek('E')) {
                integral = false;
                advance();
                if (peek('+') || peek('-')) { advance(); }
                while (pos_ < text_.size() && digit(text_[pos_])) { advance(); }
            }
            if (integral) {
                std::int64_t number = 0;
                const auto* first = text_.data() + begin;
                const auto result = std::from_chars(first, text_.data() + pos_, number);
                if (result.ec == std::errc{} && result.ptr == text_.data() + pos_) {
                    value.kind = ResponseValue::Kind::integer;
                    value.number = number;
                }
            }
            return true; // Non-integral or oversized numbers stay kind=other.
        }
        return false;
    }
};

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
    std::wstring name = L"\\\\.\\pipe\\companion-deepl-";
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

struct RequestPlan {
    std::string line;      // Canonical request JSON (no trailing newline).
    std::string binding;   // Identity digest echoed by the worker.
    std::vector<std::string> history; // Context source texts in sent order.
    bool ok = false;
};
// Builds the exact worker request contract: one confirmed English source, an
// explicit-user provenance, scheduler-authored confirmed context and identity
// digests. The binding is the digest of the object without the binding field,
// matching the worker's canonical serialization byte for byte.
RequestPlan build_request(const DeeplWorkerOptions& options, const TranslationInput& input) {
    RequestPlan plan;
    std::vector<std::string> items;
    items.reserve(input.context.size());
    for (const auto& item : input.context) {
        const auto digest = observation_digest(item.source_text);
        if (digest.empty()) { return {}; }
        plan.history.push_back(item.source_text);
        items.push_back(json_object({
            {"frame_sha256", json_string(digest)},
            {"sample_id", json_string(item.sample_id)},
            {"scene_id", json_string(input.scene_id)},
            {"source_provenance", json_object({
                {"admission", json_string("user_confirmed")},
                {"confirmation", json_string("explicit_user")},
            })},
            {"source_text", json_string(item.source_text)},
        }));
    }
    const auto source_frame = observation_digest(input.source_text);
    const auto uuid = request_uuid();
    if (source_frame.empty() || uuid.empty()) { return {}; }
    // Opaque selection/source provenance digests; stable for one selection.
    const auto manifest = sha256_hex(json_object({
        {"kind", json_string("companion-native-selection-v1")},
        {"ocr_epoch", json_int(static_cast<std::int64_t>(input.identity.ocr_epoch))},
        {"region_generation", json_int(static_cast<std::int64_t>(input.identity.region_generation))},
        {"region_index", json_int(static_cast<std::int64_t>(input.identity.region_index))},
        {"session_id", json_string(std::to_string(input.identity.session_id))},
    }));
    const auto media = sha256_hex(json_object({
        {"kind", json_string("companion-native-source-v1")},
        {"ocr_epoch", json_int(static_cast<std::int64_t>(input.identity.ocr_epoch))},
        {"region_generation", json_int(static_cast<std::int64_t>(input.identity.region_generation))},
        {"session_id", json_string(std::to_string(input.identity.session_id))},
    }));
    std::string context_json = "[";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) { context_json += ','; }
        context_json += items[i];
    }
    context_json += "]";
    const auto context_digest = sha256_hex(context_json);
    if (manifest.empty() || media.empty() || context_digest.empty()) { return {}; }
    const auto admission = input.admission == TranslationAdmission::automatic_opt_in
        ? "automatic_opt_in" : "user_confirmed";
    std::vector<JsonField> fields = {
        {"context", context_json},
        {"context_sha256", json_string(context_digest)},
        {"frame_sha256", json_string(source_frame)},
        {"generation", json_int(static_cast<std::int64_t>(input.identity.region_generation))},
        {"manifest_sha256", json_string(manifest)},
        {"media_sha256", json_string(media)},
        {"provider_fingerprint", json_string(options.provider_fingerprint)},
        {"request_id", json_string(uuid)},
        {"sample_id", json_string(input.sample_id)},
        {"scene_id", json_string(input.scene_id)},
        {"schema_version", json_int(1)},
        {"session_id", json_string(std::to_string(input.identity.session_id))},
        {"source_language", json_string("en")},
        {"source_provenance", json_object({
            {"admission", json_string(admission)},
            {"confirmation", json_string("explicit_user")},
            {"observation_sequence", json_int(static_cast<std::int64_t>(input.identity.sequence_id))},
        })},
        {"source_revision", json_int(static_cast<std::int64_t>(input.identity.source_revision))},
        {"source_text", json_string(input.source_text)},
        {"target_language", json_string("tr")},
    };
    plan.binding = sha256_hex(json_object(fields));
    if (plan.binding.empty()) { return {}; }
    fields.push_back({"binding", json_string(plan.binding)});
    plan.line = json_object(std::move(fields));
    plan.ok = true;
    return plan;
}
}

struct DeeplWorkerProvider::State {
    DeeplWorkerOptions options;
    Pipe input, output;
    Handle job, process, thread, diagnostic;
    bool assigned = false;
    TranslationStatus failure = TranslationStatus::unavailable;
    explicit State(DeeplWorkerOptions value) : options(std::move(value)) {}
    ~State() { close(); }
    void close() {
        if (process) {
            if (assigned && job) { TerminateJobObject(job.get(), 1); }
            else { TerminateProcess(process.get(), 1); }
        }
        // Reap local overlapped I/O before releasing its buffers/OVERLAPPED.
        cancel_pipe(input);
        cancel_pipe(output);
        if (process) { WaitForSingleObject(process.get(), 3000); }
        thread.reset(); process.reset(); diagnostic.reset(); job.reset(); assigned = false;
        input = Pipe{};
        output = Pipe{};
    }
    bool write_all(Pipe& pipe, void* bytes, std::size_t size,
        std::stop_token stop, std::chrono::steady_clock::time_point deadline) {
        std::size_t offset = 0;
        while (offset < size) {
            if (stop.stop_requested()) { failure = TranslationStatus::cancelled; return false; }
            if (std::chrono::steady_clock::now() >= deadline) { failure = TranslationStatus::timeout; return false; }
            ResetEvent(pipe.event.get());
            pipe.operation = {};
            pipe.operation.hEvent = pipe.event.get();
            DWORD count = 0;
            const auto amount = static_cast<DWORD>(std::min(chunk_size, size - offset));
            auto* data = static_cast<unsigned char*>(bytes) + offset;
            if (!WriteFile(pipe.parent.get(), data, amount, &count, &pipe.operation)) {
                if (GetLastError() != ERROR_IO_PENDING) { failure = TranslationStatus::process_failure; return false; }
                pipe.pending = true;
                while (WaitForSingleObject(pipe.event.get(), 10) != WAIT_OBJECT_0) {
                    if (stop.stop_requested()) { failure = TranslationStatus::cancelled; return false; }
                    if (std::chrono::steady_clock::now() >= deadline) { failure = TranslationStatus::timeout; return false; }
                    if (WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0) {
                        failure = TranslationStatus::process_failure;
                        return false;
                    }
                }
                pipe.pending = false;
                if (!GetOverlappedResult(pipe.parent.get(), &pipe.operation, &count, FALSE)) {
                    failure = TranslationStatus::process_failure;
                    return false;
                }
            }
            if (!count) { failure = TranslationStatus::process_failure; return false; }
            offset += count;
        }
        return true;
    }
    // One bounded read returning whatever arrived; a response line is
    // assembled from as many read_some calls as needed.
    bool read_some(Pipe& pipe, void* bytes, std::size_t maximum,
        std::stop_token stop, std::chrono::steady_clock::time_point deadline, std::size_t& moved) {
        moved = 0;
        if (stop.stop_requested()) { failure = TranslationStatus::cancelled; return false; }
        if (std::chrono::steady_clock::now() >= deadline) { failure = TranslationStatus::timeout; return false; }
        ResetEvent(pipe.event.get());
        pipe.operation = {};
        pipe.operation.hEvent = pipe.event.get();
        DWORD count = 0;
        if (!ReadFile(pipe.parent.get(), bytes, static_cast<DWORD>(maximum), &count, &pipe.operation)) {
            if (GetLastError() != ERROR_IO_PENDING) { failure = TranslationStatus::process_failure; return false; }
            pipe.pending = true;
            while (WaitForSingleObject(pipe.event.get(), 10) != WAIT_OBJECT_0) {
                if (stop.stop_requested()) { failure = TranslationStatus::cancelled; return false; }
                if (std::chrono::steady_clock::now() >= deadline) { failure = TranslationStatus::timeout; return false; }
                if (WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0) {
                    failure = TranslationStatus::process_failure;
                    return false;
                }
            }
            pipe.pending = false;
            if (!GetOverlappedResult(pipe.parent.get(), &pipe.operation, &count, FALSE)) {
                failure = TranslationStatus::process_failure;
                return false;
            }
        }
        if (!count) { failure = TranslationStatus::process_failure; return false; }
        moved = count;
        return true;
    }
    bool read_line(std::string& line, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) {
        line.clear();
        std::string accumulated;
        std::array<unsigned char, chunk_size> buffer{};
        for (;;) {
            const auto position = accumulated.find('\n');
            if (position != std::string::npos) {
                if (position > options.max_response_bytes) { failure = TranslationStatus::output_limit; return false; }
                if (accumulated.size() > position + 1) {
                    // Exactly one response line; trailing data is untrusted.
                    failure = TranslationStatus::invalid_output;
                    return false;
                }
                line.assign(accumulated, 0, position);
                if (!line.empty() && line.back() == '\r') { line.pop_back(); }
                return true;
            }
            if (accumulated.size() > options.max_response_bytes + 1) {
                failure = TranslationStatus::output_limit;
                return false;
            }
            std::size_t moved = 0;
            if (!read_some(output, buffer.data(), buffer.size(), stop, deadline, moved)) { return false; }
            accumulated.append(reinterpret_cast<const char*>(buffer.data()), moved);
        }
    }
    bool start(std::stop_token stop, std::chrono::steady_clock::time_point deadline) {
        close();
        failure = TranslationStatus::unavailable;
        if (stop.stop_requested()) { failure = TranslationStatus::cancelled; return false; }
        if (std::chrono::steady_clock::now() >= deadline) { failure = TranslationStatus::timeout; return false; }
        if (!local_absolute_path(options.python_executable) || !local_absolute_path(options.bootstrap) ||
            !local_absolute_path(options.configuration)) { return false; }
        if (!make_pipe(input, true) || !make_pipe(output, false)) { return false; }
        SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
        diagnostic.reset(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            &security, OPEN_EXISTING, 0, nullptr));
        job.reset(CreateJobObjectW(nullptr, nullptr));
        if (!diagnostic || !job) { return false; }
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_JOB_MEMORY;
        limits.BasicLimitInformation.ActiveProcessLimit = 1;
        limits.JobMemoryLimit = 512ULL * 1024 * 1024;
        if (!SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
            return false;
        }
        HANDLE inherited[] = {input.child.get(), output.child.get(), diagnostic.get()};
        Attributes attributes;
        if (!attributes.initialize(inherited)) { return false; }
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        startup.StartupInfo.wShowWindow = SW_HIDE;
        startup.StartupInfo.hStdInput = inherited[0];
        startup.StartupInfo.hStdOutput = inherited[1];
        startup.StartupInfo.hStdError = inherited[2];
        startup.lpAttributeList = attributes.list;
        auto command = quote(options.python_executable.native()) + L" -I " +
            quote(options.bootstrap.native()) + L" " + quote(options.configuration.native()) + L" --serve";
        PROCESS_INFORMATION created{};
        if (!CreateProcessW(options.python_executable.c_str(), command.data(), nullptr, nullptr, TRUE,
            CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
            &startup.StartupInfo, &created)) { return false; }
        process.reset(created.hProcess);
        thread.reset(created.hThread);
        input.child.reset();
        output.child.reset();
        diagnostic.reset();
        if (!AssignProcessToJobObject(job.get(), process.get())) { return false; }
        assigned = true;
        BOOL member = FALSE;
        if (!IsProcessInJob(process.get(), job.get(), &member) || !member ||
            ResumeThread(thread.get()) == static_cast<DWORD>(-1)) { return false; }
        thread.reset();
        return true;
    }
};

DeeplWorkerProvider::DeeplWorkerProvider(DeeplWorkerOptions options)
    : state_(std::make_unique<State>(std::move(options))) {
    const auto& bounded = state_->options;
    if (!hex64(bounded.provider_fingerprint) ||
        bounded.max_request_bytes == 0 || bounded.max_request_bytes > 1024 * 1024 ||
        bounded.max_response_bytes == 0 || bounded.max_response_bytes > 4 * 1024 * 1024 ||
        bounded.max_source_bytes == 0 || bounded.max_source_bytes > 64 * 1024 ||
        bounded.max_context_entries == 0 || bounded.max_context_entries > 8 ||
        bounded.max_translation_bytes == 0 || bounded.max_translation_bytes > 64 * 1024) {
        throw std::invalid_argument("Invalid DeepL worker options");
    }
    // Bounded eager spawn; failures surface as unavailability, never a throw.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    if (!state_->start({}, deadline)) { state_->close(); }
}
DeeplWorkerProvider::~DeeplWorkerProvider() = default;
bool DeeplWorkerProvider::available() const noexcept {
    if (!state_ || !state_->process) { return false; }
    return WaitForSingleObject(state_->process.get(), 0) == WAIT_TIMEOUT;
}
TranslationResult DeeplWorkerProvider::translate(const TranslationInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) {
    const auto make = [&](TranslationStatus status) {
        TranslationResult result;
        result.identity = input.identity;
        result.status = status;
        return result;
    };
    try {
        if (stop.stop_requested()) { return make(TranslationStatus::cancelled); }
        if (std::chrono::steady_clock::now() >= deadline) { return make(TranslationStatus::timeout); }
        if (!valid_source_text(input.source_text) || input.source_text.size() > state_->options.max_source_bytes ||
            input.sample_id.empty() || input.sample_id.size() > 128 ||
            input.scene_id.empty() || input.scene_id.size() > 128 ||
            input.context.size() > state_->options.max_context_entries) {
            return make(TranslationStatus::invalid_input);
        }
        for (const auto& item : input.context) {
            if (!valid_source_text(item.source_text) || item.source_text.size() > state_->options.max_source_bytes ||
                item.sample_id.empty() || item.sample_id.size() > 128 || item.sample_id == input.sample_id) {
                return make(TranslationStatus::invalid_input);
            }
        }
        // A dead or missing owned worker is restarted before the request; a
        // cancelled or timed-out stream is always retired first.
        if (!state_->process || WaitForSingleObject(state_->process.get(), 0) == WAIT_OBJECT_0) {
            state_->close();
            if (!state_->start(stop, deadline)) {
                const auto status = state_->failure;
                state_->close();
                return make(status);
            }
        }
        const auto plan = build_request(state_->options, input);
        if (!plan.ok) { return make(TranslationStatus::process_failure); }
        if (plan.line.size() + 1 > state_->options.max_request_bytes) {
            return make(TranslationStatus::input_too_long);
        }
        std::string line = plan.line;
        line += '\n';
        if (!state_->write_all(state_->input, line.data(), line.size(), stop, deadline)) {
            const auto status = state_->failure;
            state_->close();
            return make(status);
        }
        std::string response;
        if (!state_->read_line(response, stop, deadline)) {
            const auto status = state_->failure;
            state_->close();
            return make(status);
        }
        if (stop.stop_requested()) { state_->close(); return make(TranslationStatus::cancelled); }
        if (std::chrono::steady_clock::now() >= deadline) { state_->close(); return make(TranslationStatus::timeout); }
        ParsedResponse parsed;
        ResponseParser parser(response);
        if (!parser.parse(parsed)) { state_->close(); return make(TranslationStatus::invalid_output); }
        std::string binding;
        if (!parsed.get_string("binding", binding) || binding != plan.binding) {
            // Wrong identity or a binding-less rejection: the stream is untrusted.
            state_->close();
            return make(TranslationStatus::invalid_output);
        }
        std::string fingerprint;
        if (!parsed.get_string("provider_fingerprint", fingerprint) ||
            fingerprint != state_->options.provider_fingerprint) {
            state_->close();
            return make(TranslationStatus::protocol_error);
        }
        std::string status_text;
        if (!parsed.get_string("status", status_text)) {
            state_->close();
            return make(TranslationStatus::invalid_output);
        }
        std::int64_t count = 0;
        std::string sent_digest, request_fingerprint;
        bool capable = false;
        if (!parsed.get_int("sent_context_count", count) || count < 0 ||
            static_cast<std::size_t>(count) > plan.history.size() ||
            !parsed.get_string("sent_context_sha256", sent_digest) ||
            !parsed.get_string("request_fingerprint", request_fingerprint) ||
            !parsed.get_bool("context_capable", capable) || !capable) {
            state_->close();
            return make(TranslationStatus::protocol_error);
        }
        // The worker may drop the oldest history entries to fit its body
        // bound; the reported context must be exactly one sent suffix.
        std::vector<std::string> suffix(plan.history.end() - static_cast<std::ptrdiff_t>(count),
            plan.history.end());
        if (sent_digest != sha256_hex(json_string_list(suffix))) {
            state_->close();
            return make(TranslationStatus::protocol_error);
        }
        const auto expected_fingerprint = sha256_hex(json_object({
            {"binding", json_string(plan.binding)},
            {"provider_fingerprint", json_string(state_->options.provider_fingerprint)},
            {"sent_context_count", json_int(count)},
            {"sent_context_sha256", json_string(sent_digest)},
        }));
        if (request_fingerprint != expected_fingerprint) {
            state_->close();
            return make(TranslationStatus::protocol_error);
        }
        if (status_text != "ok") {
            bool used = false;
            std::string text;
            if (parsed.get_bool("context_used", used) && used) {
                state_->close();
                return make(TranslationStatus::protocol_error);
            }
            if (parsed.get_string("translation_text", text) && !text.empty()) {
                state_->close();
                return make(TranslationStatus::protocol_error);
            }
            auto result = make(map_status(status_text));
            std::int64_t http = 0;
            if (parsed.get_int("http_status", http) && http >= 100 && http <= 599) {
                result.provider_http_status = static_cast<unsigned>(http);
            }
            // Typed provider errors keep the warm worker usable.
            return result;
        }
        std::string text;
        if (!parsed.get_string("translation_text", text) || text.empty() ||
            text.size() > state_->options.max_translation_bytes || !valid_source_text(text)) {
            state_->close();
            return make(TranslationStatus::invalid_output);
        }
        bool used = false;
        if (!parsed.get_bool("context_used", used) || used != (count > 0)) {
            state_->close();
            return make(TranslationStatus::protocol_error);
        }
        std::string model_used, model_requested;
        if (!parsed.get_string("model_type_used", model_used) || !allowlisted_model(model_used) ||
            !parsed.get_string("model_type_requested", model_requested) || !allowlisted_model(model_requested)) {
            state_->close();
            return make(TranslationStatus::protocol_error);
        }
        auto result = make(TranslationStatus::success);
        result.text_utf8 = std::move(text);
        result.context_used = used;
        result.sent_context_count = static_cast<std::uint64_t>(count);
        std::int64_t billed = 0;
        if (parsed.get_int("billed_characters", billed)) {
            if (billed < 0) { state_->close(); return make(TranslationStatus::invalid_output); }
            result.billed_characters = static_cast<std::uint64_t>(billed);
        }
        result.model_type_used = std::move(model_used);
        result.model_type_requested = std::move(model_requested);
        return result;
    } catch (const std::bad_alloc&) { return make(TranslationStatus::resource_limit); }
    catch (...) { state_->close(); return make(TranslationStatus::process_failure); }
}
}
