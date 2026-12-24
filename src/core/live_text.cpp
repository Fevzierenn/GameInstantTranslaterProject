#include "companion/live_text.hpp"
#include <algorithm>
#include <stdexcept>

namespace companion {
LiveTextAction LiveTextGate::observe(const std::string& text, TimePoint now) {
    const bool repeated = text == previous_;
    previous_ = text;
    if (text.empty()) {
        unstable_since_.reset();
        if (current_.empty()) { return LiveTextAction::none; }
        if (!empty_since_) { empty_since_ = now; }
        if (now - *empty_since_ < options_.linger) { return LiveTextAction::none; }
        current_.clear();
        return LiveTextAction::clear;
    }
    empty_since_.reset();
    if (text == current_) {
        unstable_since_.reset();
        if (now - refreshed_at_ < options_.refresh_interval) { return LiveTextAction::none; }
        refreshed_at_ = now;
        return LiveTextAction::refresh;
    }
    if (!unstable_since_) { unstable_since_ = now; }
    if (!repeated && now - *unstable_since_ < options_.unstable_limit) { return LiveTextAction::none; }
    first_seen_ = *unstable_since_;
    unstable_since_.reset();
    current_ = text;
    refreshed_at_ = now;
    return LiveTextAction::submit;
}
void LiveTextGate::reset() { *this = LiveTextGate(options_); }

bool has_translatable_letters(const std::string& text) {
    return std::any_of(text.begin(), text.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<unsigned char>(c) >= 0x80;
    });
}

LiveTranslationProvider::LiveTranslationProvider(std::unique_ptr<TranslationProvider> inner, std::size_t capacity,
    std::unique_ptr<TranslationMemory> memory)
    : inner_(std::move(inner)), capacity_(capacity), memory_(std::move(memory)) {
    if (!inner_ || !capacity_) { throw std::invalid_argument("Invalid translation cache"); }
}
void LiveTranslationProvider::remember(const TranslationInput& input) {
    last_line_ = input.acquired_at;
    if (!recent_.empty() && recent_.back().source_text == input.source_text) { return; }
    recent_.push_back({input.sample_id, input.source_text});
    if (recent_.size() > context_lines) { recent_.erase(recent_.begin()); }
}
TranslationResult LiveTranslationProvider::translate(const TranslationInput& input, std::stop_token stop,
    std::chrono::steady_clock::time_point deadline) {
    if (stop.stop_requested()) { return {input.identity, TranslationStatus::cancelled, {}}; }
    if (input.scene_id != scene_ || input.identity.region_generation != generation_ ||
        input.acquired_at - last_line_ > conversation_gap) {
        recent_.clear();
        scene_ = input.scene_id;
        generation_ = input.identity.region_generation;
    }
    const auto found = std::find_if(entries_.begin(), entries_.end(),
        [&](const Entry& entry) { return entry.source == input.source_text; });
    if (found != entries_.end()) {
        std::rotate(entries_.begin(), found, found + 1);
        auto result = entries_.front().result;
        result.identity = input.identity;
        result.from_cache = true;
        remember(input);
        return result;
    }
    if (const auto known = memory_ ? memory_->find(input.source_text) : std::nullopt) {
        TranslationResult result{input.identity, TranslationStatus::success, *known};
        result.from_cache = true;
        entries_.push_front({input.source_text, result});
        if (entries_.size() > capacity_) { entries_.pop_back(); }
        remember(input);
        return result;
    }
    auto request = input;
    for (const auto& line : recent_) {
        if (line.sample_id != input.sample_id) { request.context.push_back(line); }
    }
    auto result = inner_->translate(request, {}, deadline);
    if (result.status == TranslationStatus::success && result.identity == input.identity) {
        entries_.push_front({input.source_text, result});
        if (entries_.size() > capacity_) { entries_.pop_back(); }
        if (memory_) { memory_->remember(input.source_text, result.text_utf8); }
    }
    remember(input);
    return result;
}
}
