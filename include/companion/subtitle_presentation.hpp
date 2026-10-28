#pragma once
#include "companion/ocr.hpp"
#include <memory>

namespace companion {
// Temporal agreement describes repeated observations, never OCR correctness,
// provider confidence or eligibility for translation.
enum class SubtitlePresentationPhase { waiting, provisional, temporal_agreement, empty, expired };

struct SubtitlePresentationOptions {
    std::chrono::milliseconds display_ttl{1500};
    std::size_t max_text_bytes = 64 * 1024;
    // Owner-thread, monotonic, nonthrowing clock; injection enables fake clocks.
    std::function<std::chrono::steady_clock::time_point()> now = [] {
        return std::chrono::steady_clock::now();
    };
};

struct SubtitlePresentationState {
    SubtitlePresentationPhase phase = SubtitlePresentationPhase::waiting;
    std::string text_utf8;
    // These describe the displayed text, independently of a later empty/failure.
    std::optional<OcrIdentity> displayed_identity;
    std::optional<std::chrono::steady_clock::time_point> acquired_at;
    std::optional<std::chrono::steady_clock::time_point> display_expires_at;
    std::optional<OcrIdentity> latest_observation_identity;
    std::optional<OcrStatus> latest_observation_status;
    std::optional<std::chrono::steady_clock::time_point> latest_observation_acquired_at;
    std::size_t consistency_count = 0; // Capped at two; never a confidence score.
};

// All operations, including destruction, belong to the constructing thread.
// Consumes scheduler-accepted observations, never raw provider results. At most
// three regions retain one bounded string each; returned snapshots own copies.
// No images, history, token unions or longest-string preference are retained.
class SubtitlePresentation final {
public:
    explicit SubtitlePresentation(SubtitlePresentationOptions options = {});
    ~SubtitlePresentation();
    SubtitlePresentation(const SubtitlePresentation&) = delete;
    SubtitlePresentation& operator=(const SubtitlePresentation&) = delete;
    SubtitlePresentation(SubtitlePresentation&&) = delete;
    SubtitlePresentation& operator=(SubtitlePresentation&&) = delete;
    void configure(std::uint64_t session_id, std::uint64_t generation,
        std::uint64_t ocr_epoch, std::size_t region_count);
    // Clears all presentation/observation state and disables consumption until
    // configure supplies the scheduler's new epoch.
    void reset();
    // False rejects foreign, duplicate, non-increasing sequence/acquisition,
    // future or malformed input. Rejected input never votes or renews freshness.
    // Empty/failure observations do not renew displayed-text acquisition TTL.
    bool consume(const OcrResult& observation);
    // Call periodically even when no frames/completions arrive to expire text.
    SubtitlePresentationState region_state(std::size_t region_index) const;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
