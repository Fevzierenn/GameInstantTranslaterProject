#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace companion {

// Translation request/result identity. The fields mirror the OCR observation
// scopes: the capture session that produced the source, the selected-region
// generation (reselection advances it), the OCR epoch (provenance of the
// observing scheduler, not this scheduler's internal counter), the observation
// sequence and the source revision (an edit/correction of the same
// observation advances it). A result is only ever displayed for exactly the
// identity it was requested for; every older identity is discarded.
struct TranslationIdentity {
    std::uint64_t session_id{}, region_generation{}, ocr_epoch{}, sequence_id{}, source_revision{};
    std::size_t region_index{};
    bool operator==(const TranslationIdentity&) const = default;
};

// How a source was admitted. confirmed_source is an explicit user approval of
// the exact text (review/correction flow). automatic_opt_in is a hands-free
// admission of a fresh OCR observation under the explicit product opt-in.
enum class TranslationAdmission { confirmed_source, automatic_opt_in };

// One earlier user-confirmed original source. Only confirmed sources ever
// appear here; automatically admitted OCR is structurally excluded.
struct TranslationContextItem {
    std::string sample_id;   // Observation identifier of the confirmed source.
    std::string source_text; // Exact confirmed English text.
    bool operator==(const TranslationContextItem&) const = default;
};

// App-to-scheduler submission. The scheduler normalizes the text, derives the
// request identity and authors the confirmed context itself.
struct TranslationObservation {
    TranslationIdentity identity;
    std::string source_text;
    TranslationAdmission admission = TranslationAdmission::confirmed_source;
    std::chrono::steady_clock::time_point acquired_at{};
};

// Scheduler-to-provider request. sample_id/scene_id and the context are
// scheduler-authored; providers must echo the identity in every result.
struct TranslationInput {
    TranslationIdentity identity;
    std::string sample_id;
    std::string scene_id;
    std::string source_text;
    std::vector<TranslationContextItem> context;
    TranslationAdmission admission = TranslationAdmission::confirmed_source;
    std::chrono::steady_clock::time_point acquired_at{};
};

// Safe typed outcomes. The worker-typed codes mirror the existing DeepL
// worker status allowlist; no raw diagnostics, bodies or credentials ever
// cross this boundary.
enum class TranslationStatus {
    success, cancelled, timeout, unavailable, invalid_input, invalid_output,
    output_limit, process_failure, resource_limit, expired,
    // Typed provider failures reported by the owned worker:
    credential_missing, credential_invalid, auth_failed, rate_limited,
    quota_exhausted, provider_unavailable, provider_http_error,
    unsupported_model_type, input_too_long, request_timeout, network_error,
    tls_error, http_response_bound, invalid_argument, endpoint_key_mismatch,
    protocol_error, backend_error
};

struct TranslationResult {
    TranslationIdentity identity;
    TranslationStatus status = TranslationStatus::process_failure;
    std::string text_utf8; // Turkish output; only success carries text.
    // Equivalence hit: the retained result was rebound to this identity and
    // no billable provider request ran for it.
    bool from_cache = false;
    // Allowlisted provider metadata, validated by the adapter.
    bool context_used = false;
    std::uint64_t sent_context_count = 0;
    std::optional<std::uint64_t> billed_characters{};
    std::string model_type_used{}, model_type_requested{};
    std::optional<unsigned> provider_http_status{};
    // Scheduler-authored provenance; providers cannot override these.
    std::chrono::steady_clock::time_point acquired_at{};
    std::chrono::milliseconds sample_age{}, latency{};
};

class TranslationProvider {
public:
    virtual ~TranslationProvider() = default;
    // Construction/use/destruction occur on the single scheduler worker
    // thread. Factory execution and provider destruction must finish in
    // bounded time. Implementations must enforce deadline/output limits and
    // finish cancellation/cleanup in bounded time; a stop_token cannot
    // terminate an arbitrary blocking provider. A cancelled or timed-out
    // request must retire its owned stream so a later request can restart it.
    virtual TranslationResult translate(const TranslationInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) = 0;
};

enum class TranslationPhase { waiting, pending, terminal, cleared };

struct TranslationRegionState {
    TranslationIdentity identity;
    TranslationPhase phase = TranslationPhase::waiting;
    std::optional<TranslationStatus> status;
    std::string text_utf8;
    std::optional<std::chrono::steady_clock::time_point> acquired_at;
    std::chrono::milliseconds sample_age{};
    // Display freshness anchor: acquired_at + display_ttl. Past it the view
    // reports expired and no text; a completion is never fabricated.
    std::optional<std::chrono::steady_clock::time_point> display_expires_at;
    bool work_pending = false;
    bool from_cache = false;
};

struct TranslationCompletion {
    TranslationResult result;
    // Compares with the last accepted success. Refresh the view from
    // region_state() even when identical Turkish text returns after pending.
    bool text_changed = false;
};

struct TranslationSchedulerOptions {
    // Whole-request budget handed to the provider (mirrors the existing 2.5 s
    // owned DeepL deadline; cleanup can exceed it).
    std::chrono::milliseconds timeout{2500};
    // Freshness bound for AUTOMATIC admissions only; a confirmed source is an
    // explicit user action and is never age-gated. An automatic completion
    // delivered after this window is reported expired, never as fresh text.
    std::chrono::milliseconds max_admission_age{3500};
    // The Turkish display follows the source observation's lifetime.
    std::chrono::milliseconds display_ttl{3500};
    std::size_t max_source_bytes = 8192;
    std::size_t max_translation_bytes = 16384;
    // Confirmed-context window; matches the provider's earlier-source bound.
    std::size_t max_context_entries = 4;
    // Explicit hands-free opt-in. Without it automatic submissions are
    // rejected outright.
    bool automatic_admission_enabled = false;
    // Automatic-admission eligibility: sources strictly shorter than this
    // many UTF-8 bytes are provisional (single characters, HUD numbers) and
    // are not admitted. Zero disables the floor.
    std::size_t automatic_min_source_bytes = 12;
    // Opaque provider/configuration identity (for DeepL the 64-hex worker
    // fingerprint). Equivalence is scoped to it; a result produced under a
    // different identity is never reused or revived.
    std::string provider_identity;
    // Called on owner and worker threads. Must be thread-safe, monotonic and
    // nonthrowing; injection permits deterministic freshness/expiry tests.
    std::function<std::chrono::steady_clock::time_point()> now = [] {
        return std::chrono::steady_clock::now();
    };
};

// All controls (including destruction) belong to the creating owner thread.
// Noncopyable/nonmovable. One selected region, at most one active provider
// invocation, one pending replacement and one completion mailbox; poll drains
// the mailbox before the worker can dispatch again, so pending work stays
// bounded. Confirmed history is per session/selection/scene and only ever
// contains user-confirmed sources. A completion that no longer matches the
// latest submitted identity is discarded before display and counted.
class TranslationScheduler final {
public:
    using ProviderFactory = std::function<std::unique_ptr<TranslationProvider>()>;
    explicit TranslationScheduler(ProviderFactory factory, TranslationSchedulerOptions options = {});
    ~TranslationScheduler();
    TranslationScheduler(const TranslationScheduler&) = delete;
    TranslationScheduler& operator=(const TranslationScheduler&) = delete;
    TranslationScheduler(TranslationScheduler&&) = delete;
    TranslationScheduler& operator=(TranslationScheduler&&) = delete;
    // Binds the source session and selected-region generation. Any change, or
    // any repeat call, resets confirmed history, retained results, pending
    // work and the display. Call once per selection/session and re-call on
    // reselection or source-loss recovery.
    void configure(std::uint64_t session_id, std::uint64_t region_generation);
    // Scene boundary: confirmed history is discarded, the scene advances and
    // pending/retained results are invalidated so no old-scene context or
    // completion survives into the new scene.
    void advance_scene();
    // Trusted clear of the current observation: cancels bounded pending work,
    // clears the displayed Turkish and retained results. Confirmed history is
    // preserved (the same scene continues).
    void clear_region();
    // Submits the current approved source. Confirmed admissions enter the
    // confirmed history after this request's context is fixed and are never
    // age-gated. Automatic admissions require the opt-in flag, a fresh
    // observation and the documented length policy; they never enter the
    // confirmed history. Older identities than the latest submit are ignored.
    // Accepted work normally clears the display and enters pending. An
    // equivalent automatic refresh can keep the fresh displayed result until
    // poll() applies the new observation or the old result expires.
    // Returns false when the submission was rejected or ignored.
    bool submit(TranslationObservation value);
    // Identity-stale completions are discarded; automatic completions past the
    // admission window are reported expired with no text.
    std::optional<TranslationCompletion> poll();
    bool completion_ready() const; // Observes the mailbox without draining it.
    // Owner-thread snapshot including active, pending and posted work.
    bool has_work() const;
    // Display state; reports expired/empty past display_expires_at without
    // fabricating an observation. Call periodically even when idle.
    TranslationRegionState region_state() const;
    // Late replies for an older identity dropped before display; observable
    // so tests can assert they never surface.
    std::uint64_t discarded_completions() const;
    // Repeated identical observations served from the retained result without
    // a second billable provider request.
    std::uint64_t equivalence_hits() const;
    std::size_t confirmed_history_size() const;
    // Pending input, in-flight work, retained result and history text bytes.
    std::size_t retained_bytes() const;
    void request_shutdown(); // Invalidates and requests cooperative stop; does not join.
    bool shutdown_complete() const; // Poll while keeping the application's UI responsive.
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
