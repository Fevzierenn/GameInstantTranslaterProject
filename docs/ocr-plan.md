# First Local OCR Slice - Reviewable Implementation Plan

Status: steps 1-4 separately authorized and completed on 2026-10-28; [portable verification](ocr-core-verification.md), [controlled-process verification](ocr-process-verification.md), [real-engine fixture verification](ocr-engine-verification.md). Step 3 continuation covered isolated local engine/model supply and the fixture harness. Step 4 UI integration is complete with generated-content checks; see [UI verification](ocr-ui-verification.md). Live PS5 OCR remains a separately confirmed manual trial. Original design: 2026-10-24. See [ADR 0005](adr/0005-local-ocr-orchestration.md) and [feasibility evidence](ocr-feasibility.md). Astra architecture routing is explicit; actual runtime identity is not independently exposed. Sol implemented, tested and independently reviewed the steps; [process design](ocr-process-design.md) records the focused Astra handoff for step 2.

## Scope and Approval Prerequisites

Recognize English text from existing genuinely stable regions, offline, and show source text/status beside the independent live/stable previews. Turkish translation, overlays, audio, cloud credentials, automatic language detection, packaging changes and mobile are excluded. Preserve TV/controller gameplay.

Step 1 approval covers portable contracts/scheduling and fake-provider tests; step 2 approval covers the Windows provider and controlled fake-child tests. Neither needs an engine installation or live capture. Before real-engine checks, choose the dependency supply route: user supplies a trusted local Tesseract executable with its required DLLs and `eng.traineddata`, or separately authorizes obtaining those files into an isolated local directory. Agree executable/model paths and pin actual bundle/model versions, provenance and hashes without private machine details. Inventory the matching runtime/Leptonica DLL closure; verify `--version` and `--list-langs`. No system-wide installation or PATH modification is required. Upstream's Windows download guidance links third-party builds; official source documentation is not a claim that an arbitrary Windows binary is trusted or compatible. Real-engine checks depend on verifying the supplied executable and model. Live PS5 checks additionally require confirmation of the target.

## Ownership, Scheduling and Budgets

The supply prerequisites above were satisfied for the step 3 generated fixtures by the pinned local bundle/model in [the provenance manifest](ocr-engine-manifest.json), without running an installer or changing PATH. This does not authorize replacing the runtime silently, redistributing it or capturing an unconfirmed game target.

1. UI/owner thread calls RegionPipeline as today. Convert an emitted batch synchronously into immutable 8-bit grayscale buffers using a documented integer RGB luminance conversion, respecting input stride. Include metadata and original source bounds. Release all batch `FramePtr`s before the next pipeline call; no worker/result holds them. Preview storage must not retain the emitted crop either. Do not copy an entire source frame for OCR.
2. Maintain one running provider call and at most one latest pending input per region (maximum three). Use shared immutable grayscale input ownership with a central allocation ledger: active plus pending plus temporary conversion allocations never exceed 20 MiB. Retire superseded pending allocations before constructing replacements. Account for an old active job across configuration changes; do not start a second worker to escape cancellation. Existing source, signature, crop and preview budgets remain additional, not part of an alleged whole-process memory cap.
3. Preserve all three stable updates in an admitted batch subject to conversion success, updating each region's latest sequence before dispatch. On newer stable input, invalidate/cancel older running work for that region and replace its pending slot. Choose pending regions round-robin, taking their latest sequence, to avoid fixed-index starvation. Cancellation must finish before another child starts. Allocation/provider failures are explicit statuses, never successful OCR. The visual pipeline has already acknowledged its emitted state; conversion failures follow the same no-automatic-retry policy as provider failures below.
4. Admission and invalidation run on the owner thread; the worker owns the provider. Results cross a bounded mailbox (one terminal completion, drained before further dispatch); no crop/image appears in a result. Accept completion only when session/generation/OCR epoch and latest requested region sequence still match. A completion posted before a reset is also rejected after reset. Show pending state while replacing text; never display an obsolete completion as current text.
5. RegionPipeline already acknowledges emitted visual states. A failed OCR call will therefore not automatically repeat on identical stable frames. For this first slice, show the failure and allow the next stable visual change or explicit restart/reconfiguration to submit again; no automatic retry loop or successful-text cache entry. An explicit image-retaining retry feature is deferred.

## Provider and UI Contract

The provider accepts owned pixels plus identity, returns validated UTF-8 text or a typed terminal error, and supports cooperative stop plus a monotonic deadline. Initial CLI defaults are engineering limits, not measured performance: five-second deadline per child, 64 KiB text output, 16 KiB drained diagnostic allowance. Terminate on overflow; discard raw stderr and show a fixed safe error. Stream PGM header and existing grayscale bytes without a second full encoded-image buffer. Keep pipe chunks bounded (for example 16 KiB); drain both child output pipes while feeding stdin and close stdin at end. Validate the shipped Tesseract/Leptonica build accepts this path with a fixture before UI integration.

Create the Windows child hidden with explicit argument quoting, restricted handle inheritance and a private kill-on-close job where available. Treat failure to establish reliable ownership/termination as startup failure. Pipe/process supervision must permit cancellation without depending on child output; no sequential write-all-then-read design. Timeout, nonzero exit, invalid UTF-8, unavailable model, output overflow and cancellation are distinct statuses. Never include recognized text or raw child stderr in logs; counters, elapsed durations and fixed error codes suffice.

The UI polls completions; it never waits for OCR or touches worker-owned provider state. On close: invalidate, request stop, initiate child termination and keep message processing responsive while worker cleanup completes. Do not detach a thread referencing destroyed state or perform an unbounded UI-thread join. The adapter must own cancellable pipe I/O and bounded child cleanup; if graceful cleanup fails, terminate its child/job, cancel its own I/O and finish supervision before releasing shared state. These guarantees must be tested using a deliberately unresponsive fake child, not assumed from `stop_token` alone.

Normalize line endings and trim only surrounding ASCII whitespace, then compare against the immediately preceding accepted successful text per region/epoch. Update dedup state even when the new successful text is empty, clearing displayed text. Repeated identical success emits no text-change event but still updates current status/sequence. Errors/cancellation/stale completions never overwrite dedup state. A -> B -> A must emit all three. Reset clears display/dedup immediately. No confidence threshold applies when confidence is unavailable.

## Implementation Order and Acceptance

| Step / ownership | Deliverable and check |
| --- | --- |
| 1. Sol: portable contracts, `src/core/ocr_scheduler.cpp`, `include/companion/ocr.hpp` | Fake-provider deterministic scheduling, identity, dedup and bounded-memory tests. No engine dependency. |
| 2. Sol: `src/adapters/windows/tesseract_cli_provider.cpp` and opt-in build wiring | Explicit dependency paths; controlled fake child checks deadline, stderr/stdout backpressure, overflow, early exit and shutdown. No capture or cloud. |
| 3. Sol: real-engine fixture harness | Generated English line/block fixtures with known text; verify PGM stdin, UTF-8 output, model loading and empty image behavior. Record actual engine/model/version and observed results; do not promise universal exact recognition. |
| 4. Sol: `apps/regions_debug/` UI integration | Turkish user-facing status/source-text labels, copied stable preview, responsive demo controls; sanitized generated-content evidence only. |
| 5. Verification and handoff | Debug/Release and capture-OFF tests; optional engine checks reported separately, missing engine is explicit skip. Update current-state and verification evidence. Manual PS5 trial only after target authorization. |

Required deterministic cases: pending replacement; newer same-region input arriving during execution; generation/session/epoch invalidation and region reuse; A/A, A/B/A, empty/text/empty and error/same-text recovery; rejected invalid UTF-8; cancellation and late completion; fair three-region service; allocation failure; aggregate budget across reset; all three regions changing while one job runs without holding any old pipeline crop; shutdown while input pipe is blocked. Use barriers/fake time rather than sleep-based timing assertions. Fake-provider text is not OCR accuracy evidence. Real-engine generated fixtures demonstrate integration only; PS5 readability, brief subtitles, moving backgrounds, latency and controller continuity remain separate unmeasured manual acceptance items.

## Original Portable API Sketch

Step 1 now implements the concrete API in `include/companion/ocr.hpp`. This original design sketch remains explanatory; optional token outputs are deferred. The implemented scheduler additionally exposes owner-thread state/mailbox observations and cooperative shutdown completion so callers need not block their message loop. Provider construction/destruction and cancellation must be bounded by the provider implementation.

```cpp
struct OcrIdentity {
    std::uint64_t session_id, generation, ocr_epoch, sequence_id;
    std::size_t region_index;
};
struct OcrInput {
    OcrIdentity identity;
    PixelRegion source_bounds;
    std::size_t width, height;       // packed grayscale, stride == width
    std::chrono::steady_clock::time_point acquired_at;
    std::shared_ptr<const GrayImage> image; // ledger-accounted allocation
};
enum class OcrStatus {
    success, cancelled, timeout, unavailable, invalid_input,
    invalid_output, output_limit, process_failure, resource_limit
};
struct OcrResult {
    OcrIdentity identity;
    OcrStatus status;
    std::string text_utf8;          // present only for success; may be empty
    std::optional<std::vector<OcrToken>> tokens; // absent in CLI text slice
};
class OcrProvider {
public:
    virtual ~OcrProvider() = default;
    virtual OcrResult recognize(const OcrInput&, std::stop_token,
        std::chrono::steady_clock::time_point deadline) = 0;
};
```

`GrayImage` construction is scheduler-controlled, immutable and checked; budget accounting follows the allocation until its final owner releases it. `OcrToken`, if later implemented, contains UTF-8 text, optional crop-relative pixel bounds and optional provider-labelled confidence; zero is never used to mean absent. Provider construction/use/destruction belongs to the worker; the scheduler is noncopyable/nonmovable and its control methods belong to the UI/owner thread. The API does not expose Windows, COM, Tesseract or process types. Detailed signatures may change during implementation review without weakening these invariants.
