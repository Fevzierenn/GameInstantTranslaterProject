#include "companion/line_store.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace companion {
std::string escape_field(std::string_view value) {
    std::string result;
    result.reserve(value.size() + 8);
    for (const char c : value) {
        if (c == '\\') { result += "\\\\"; }
        else if (c == '\t') { result += "\\t"; }
        else if (c == '\n') { result += "\\n"; }
        else if (c == '\r') { result += "\\r"; }
        else { result += c; }
    }
    return result;
}
std::string unescape_field(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char next = value[i] == '\\' && i + 1 < value.size() ? value[i + 1] : '\0';
        if (next == '\\' || next == 't' || next == 'n' || next == 'r') {
            result += next == 't' ? '\t' : next == 'n' ? '\n' : next == 'r' ? '\r' : '\\';
            ++i;
        } else { result += value[i]; }
    }
    return result;
}

TranslationMemory::TranslationMemory(std::filesystem::path path, std::size_t capacity)
    : path_(std::move(path)), capacity_(capacity) {
    if (!capacity_) { throw std::invalid_argument("Invalid translation memory"); }
    std::vector<std::string> lines;
    {
        std::ifstream input(path_, std::ios::binary);
        for (std::string line; std::getline(input, line);) {
            // Only a line that ended with a newline is complete.
            if (input.eof()) { break; }
            const auto tab = line.find('\t');
            if (tab == std::string::npos || !tab || tab + 1 == line.size() ||
                line.find('\t', tab + 1) != std::string::npos) { continue; }
            lines.push_back(std::move(line));
        }
    }
    const std::size_t skipped = lines.size() > capacity_ ? lines.size() - capacity_ : 0;
    for (std::size_t i = skipped; i < lines.size(); ++i) {
        const std::string_view line = lines[i];
        const auto tab = line.find('\t');
        entries_[unescape_field(line.substr(0, tab))] = unescape_field(line.substr(tab + 1));
    }
    if (!skipped) { return; }
    // Drop the oldest lines. The old file stays in place if writing fails.
    auto temporary = path_;
    temporary += ".new";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    for (std::size_t i = skipped; i < lines.size(); ++i) { output << lines[i] << '\n'; }
    output.close();
    std::error_code ignored;
    if (output) { std::filesystem::rename(temporary, path_, ignored); }
}
std::optional<std::string> TranslationMemory::find(const std::string& source) const {
    const auto found = entries_.find(source);
    return found == entries_.end() ? std::nullopt : std::optional(found->second);
}
void TranslationMemory::remember(const std::string& source, const std::string& translation) {
    if (source.empty() || translation.empty() || entries_.size() >= capacity_ ||
        !entries_.emplace(source, translation).second) { return; }
    std::ofstream(path_, std::ios::binary | std::ios::app)
        << escape_field(source) + '\t' + escape_field(translation) + '\n';
}

bool LineHistory::add(std::chrono::system_clock::time_point time, std::chrono::milliseconds delay,
    LineOutcome outcome, std::string_view source, std::string_view translation) {
    static constexpr std::array names{"deepl", "memory", "missed", "failed"};
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
    std::ofstream output(path_, std::ios::binary | std::ios::app);
    output << std::to_string(stamp) + '\t' + std::to_string(std::max<std::int64_t>(0, delay.count())) + '\t' +
        names[static_cast<std::size_t>(outcome)] + '\t' + escape_field(source) + '\t' + escape_field(translation) + '\n';
    output.flush();
    return static_cast<bool>(output);
}
}
