#pragma once
#include "companion/line_store.hpp"
#include "companion/translation.hpp"
#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace companion {

struct LiveTextGateOptions {
    // Text that never repeats exactly (moving background, typewriter reveal)
    // is still sent after this long, so it cannot be withheld forever.
    std::chrono::milliseconds unstable_limit{900};
    // Keep the last translation readable briefly after the source disappears.
    std::chrono::milliseconds linger{1200};
    // Unchanged text refreshes the displayed result's age at this interval.
    std::chrono::milliseconds refresh_interval{1000};
};

enum class LiveTextAction { none, submit, refresh, clear };

// Turns frequent OCR reads into few translation requests: a changed text is
// submitted once two consecutive reads agree. Single-threaded value type.
class LiveTextGate {
public:
    using TimePoint = std::chrono::steady_clock::time_point;
    explicit LiveTextGate(LiveTextGateOptions options = {}) : options_(options) {}
    LiveTextAction observe(const std::string& text, TimePoint now);
    void reset();
    // When the submitted text first differed from the one before it.
    TimePoint first_seen() const { return first_seen_; }
private:
    LiveTextGateOptions options_;
    std::string current_, previous_;
    std::optional<TimePoint> unstable_since_, empty_since_;
    TimePoint refreshed_at_{}, first_seen_{};
};

// True when text has at least one letter; bare numbers and symbols need no
// translation request.
bool has_translatable_letters(const std::string& text);

// Serves repeated lines from memory, adds the preceding lines of the same
// conversation as context, and lets a started request finish even when it is
// superseded: stopping it would restart the provider process and delay the
// next line. The caller's deadline still bounds every request. An optional
// memory extends the cache across sessions.
class LiveTranslationProvider final : public TranslationProvider {
public:
    explicit LiveTranslationProvider(std::unique_ptr<TranslationProvider> inner, std::size_t capacity = 256,
        std::unique_ptr<TranslationMemory> memory = {});
    TranslationResult translate(const TranslationInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) override;
private:
    struct Entry {
        std::string source;
        TranslationResult result;
    };
    static constexpr std::size_t context_lines = 3;
    static constexpr std::chrono::seconds conversation_gap{30};
    void remember(const TranslationInput& input);
    std::unique_ptr<TranslationProvider> inner_;
    std::size_t capacity_;
    std::unique_ptr<TranslationMemory> memory_;
    std::deque<Entry> entries_; // Most recently used first.
    std::vector<TranslationContextItem> recent_;
    std::string scene_;
    std::uint64_t generation_ = 0;
    std::chrono::steady_clock::time_point last_line_{};
};
}
