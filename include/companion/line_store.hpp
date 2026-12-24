#pragma once
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace companion {

// Local tab-separated line files; tools/line_records.py reads the same format.
// Neither class throws for file problems after construction: a full or
// read-only disk must not stop live translation.
std::string escape_field(std::string_view value);
std::string unescape_field(std::string_view value);

// Translations kept between sessions, so repeated lines are not billed again.
// Belongs to one thread (the translation worker).
class TranslationMemory {
public:
    explicit TranslationMemory(std::filesystem::path path, std::size_t capacity = 20000);
    std::optional<std::string> find(const std::string& source) const;
    void remember(const std::string& source, const std::string& translation);
    std::size_t size() const { return entries_.size(); }
private:
    std::filesystem::path path_;
    std::size_t capacity_;
    std::unordered_map<std::string, std::string> entries_;
};

enum class LineOutcome { deepl, memory, missed, failed };

// Append-only record of what was read and shown. Belongs to one thread.
class LineHistory {
public:
    explicit LineHistory(std::filesystem::path path) : path_(std::move(path)) {}
    // Returns false when the line could not be written.
    bool add(std::chrono::system_clock::time_point time, std::chrono::milliseconds delay, LineOutcome outcome,
        std::string_view source, std::string_view translation);
private:
    std::filesystem::path path_;
};
}
