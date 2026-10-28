#pragma once
#include "companion/region_pipeline.hpp"
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace companion {
struct OcrIdentity {
    std::uint64_t session_id{}, generation{}, ocr_epoch{}, sequence_id{};
    std::size_t region_index{};
    bool operator==(const OcrIdentity&) const = default;
};

// Construction and allocation accounting are scheduler-controlled. The ledger
// follows the final shared owner, including provider-held references after reset.
class GrayImage final {
public:
    ~GrayImage();
    GrayImage(const GrayImage&) = delete;
    GrayImage& operator=(const GrayImage&) = delete;
    std::span<const std::uint8_t> pixels() const noexcept { return pixels_; }
private:
    friend class OcrScheduler;
    struct Ledger;
    GrayImage(std::shared_ptr<Ledger> ledger, std::size_t size);
    std::shared_ptr<Ledger> ledger_;
    std::vector<std::uint8_t> pixels_;
};
struct OcrInput {
    OcrIdentity identity;
    PixelRegion source_bounds;
    std::size_t width{}, height{}; // Packed grayscale: stride == width.
    std::chrono::steady_clock::time_point acquired_at;
    std::shared_ptr<const GrayImage> image;
};
enum class OcrStatus {
    success, cancelled, timeout, unavailable, invalid_input, invalid_output,
    output_limit, process_failure, resource_limit
};
struct OcrResult {
    OcrIdentity identity;
    OcrStatus status = OcrStatus::process_failure;
    std::string text_utf8; // Only successful results contain text; empty is valid.
};
class OcrProvider {
public:
    virtual ~OcrProvider() = default;
    // Construction/use/destruction occur on the single worker. Factory execution
    // and provider destruction must also finish in bounded time: the factory
    // receives no stop token and cannot be forcibly interrupted by this core.
    // Implementations
    // must enforce deadline/output limits and finish cancellation/cleanup in a
    // bounded time. Stop callbacks must be nonblocking and must not call scheduler
    // controls. A stop_token cannot terminate an arbitrary blocking provider.
    virtual OcrResult recognize(const OcrInput& input, std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) = 0;
};
struct OcrSchedulerOptions {
    static constexpr std::size_t image_budget = 20 * 1024 * 1024;
    std::chrono::milliseconds timeout{5000};
    std::size_t max_text_bytes = 64 * 1024;
    // Optional owner-thread allocation fault injection; throwing bad_alloc is
    // reported as resource_limit. Called after reservation, before allocation.
    std::function<void(std::size_t)> before_image_allocation;
};
enum class OcrPhase { waiting, pending, terminal };
struct OcrRegionState {
    OcrIdentity identity;
    OcrPhase phase = OcrPhase::waiting;
    std::optional<OcrStatus> status;
    std::string text_utf8;
};
struct OcrCompletion {
    OcrResult result;
    bool text_changed = false;
};

// All controls (including destruction) belong to the creating owner thread.
// Noncopyable/nonmovable; at most three regions, one active provider invocation,
// one pending input per region and one completion mailbox. Poll drains the
// mailbox before the worker can dispatch again. No API captures the desktop.
class OcrScheduler final {
public:
    using ProviderFactory = std::function<std::unique_ptr<OcrProvider>()>;
    explicit OcrScheduler(ProviderFactory factory, OcrSchedulerOptions options = {});
    ~OcrScheduler();
    OcrScheduler(const OcrScheduler&) = delete;
    OcrScheduler& operator=(const OcrScheduler&) = delete;
    OcrScheduler(OcrScheduler&&) = delete;
    OcrScheduler& operator=(OcrScheduler&&) = delete;
    void configure(std::uint64_t session_id, std::uint64_t generation, std::size_t region_count);
    void reset(); // Immediately clears text/dedup, invalidates work and advances epoch.
    // Consumes and releases every crop before returning, also on exceptions.
    // Callers must release any other crop aliases before RegionPipeline::process.
    // Batch identities advance together before dispatch; failures do not retry.
    void submit(std::vector<RegionUpdate>&& batch);
    std::optional<OcrCompletion> poll(); // Stale completions are silently discarded.
    bool completion_ready() const; // Observes the bounded mailbox without draining it.
    OcrRegionState region_state(std::size_t region_index) const;
    std::size_t image_bytes_in_use() const;
    void request_shutdown(); // Invalidates and requests cooperative stop; does not join.
    bool shutdown_complete() const; // Poll while keeping the application's UI responsive.
    // Destruction joins. Call request_shutdown and await shutdown_complete before
    // destroying on a UI thread. Bounded termination is a provider obligation.
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
