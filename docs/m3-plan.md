# M3 implementation specification

Status: implemented and validated with generated data; live-game trial pending. See [ADR 0004](adr/0004-regions-and-change-detection.md) and [verification](m3-verification.md). Architecture requested: `gpt-6-astra`; child contexts did not expose independent runtime model attestation. Both implementation workers were explicitly routed to Sol.

## File ownership and integration contract

- Core implementer: `include/companion/region_pipeline.hpp`, `src/core/region_pipeline.cpp`, `tests/region_pipeline_tests.cpp`. Reuse `Regions`, `Frame` and `PixelRegion`; do not change the native bridge.
- Native implementer: `apps/regions_debug/main.cpp` and optional app-local UI helpers. Win32/GDI only, link existing `companion_windows`, `user32`, `gdi32`.
- Coordinator: CMake integration, verification and handoff documents. Keep core tests available with Windows capture disabled. Neither implementer edits the other's files.

Implement this public portable interface (private representation is free):

```cpp
struct RegionConfiguration {
    std::uint64_t session_id;
    std::size_t frame_width, frame_height;
    NormalizedRegion content; // relative to the complete captured frame
    std::vector<NormalizedRegion> regions; // 0..3, relative to content
};
struct ChangeSettings {
    std::chrono::milliseconds sample_interval{100};
    std::chrono::milliseconds stable_duration{250};
    std::chrono::milliseconds max_observation_gap{500};
    std::size_t minimum_observations = 3;
    unsigned channel_delta = 16;
    double changed_fraction = 0.001;
};
struct RegionUpdate {
    std::size_t region_index;
    std::uint64_t generation;
    PixelRegion source_bounds; // full-frame pixel coordinates
    FramePtr crop;
};
FramePtr crop_frame(const Frame& frame, PixelRegion bounds);
class RegionPipeline {
public:
    explicit RegionPipeline(ChangeSettings settings = {});
    void configure(const RegionConfiguration& configuration);
    void reset() noexcept;
    bool configured() const noexcept;
    std::uint64_t generation() const noexcept;
    std::vector<RegionUpdate> process(const Frame& frame);
};
```

All calls use one owner thread. `process` returns only this observation's newly stable updates, at most three, and keeps no output queue. The debug consumer releases the previous batch before requesting another. Track emitted crop allocations with weak references: at most three outstanding crops and aggregate 40 MiB across configuration/reset/session boundaries; retain that tracking on reset. Admit an observation's eligible batch atomically only when all its crops fit. If retained crops exhaust capacity, emit nothing and do not advance emitted anchors, permitting retry. Build all crops before committing emitted anchors; allocation failure must not partially acknowledge work. The standalone `crop_frame` helper has no cross-call allocation pool; the pipeline enforces its own output lifetime limits. `configure` validates completely before changing state, increments a checked generation, clears signatures and pending observations. `reset` invalidates calibration and signatures; old output is rejected using configured state, generation and session. Never reset the generation counter to zero for reuse. Invalid input/configuration throws a standard exception; UI catches it, reports a concise error and remains safe. Unknown/unconfigured/session-or-dimension-mismatched frames emit nothing; mismatch invalidates calibration until explicitly configured again.

## Geometry and ownership

Validate finite normalized rectangles with positive area and inclusive [0,1] boundaries using existing `Regions::set`. Map content against captured width/height using existing floor-start/ceil-end semantics. Map each region against that integer content rectangle, then add the content offset with checked arithmetic. Thus frame chrome and letterboxing are excluded only by explicit user calibration; there is no inferred full-frame default. Up to three regions may overlap. Zero regions produces no updates.

`crop_frame` rejects empty/out-of-bounds/overflowing rectangles using subtraction-safe checks. Read only width*4 bytes per row, respecting source stride; create tightly packed BGRA8 immutable storage with stride=width*4. Preserve session, sequence, acquisition time, source PTS and color metadata; replace only width/height/stride. The crop owns its bytes and survives source/pipeline destruction. Never expose borrowed GPU or source pixel pointers.

Check budgets at configuration: sum of crop BGRA bytes <=40 MiB, and two packed RGB signatures per region together <=64 MiB, with checked arithmetic. Enforce source dimensions <=4096x2304 and BGRA frame bytes <=40 MiB. These are pipeline storage/work limits, not process memory guarantees; transient construction and caller-held outputs are additional. No arbitrary-size history or asynchronous workers.

## Change detection

Use every crop pixel's B/G/R values, ignoring alpha and row padding. No point sampling or thumbnail comparison: small subtitle edits must not disappear solely because a sample grid missed them. Store packed RGB candidate anchor and last-emitted anchor for each region. A pixel differs when any channel's absolute difference is >=16 by default. Images differ when changed pixels >=max(1, ceil(pixel_count*0.001)). Validate settings (delta 1..255, fraction (0,1], positive intervals, minimum observations >=2, max gap >= sample interval). Thresholds are heuristics; tiny/subthreshold changes can still be missed and animation can prevent stabilization.

Use `FrameMetadata::acquired_at` for gating and elapsed stability; sequence must increase within the calibrated session. Ignore duplicate/out-of-order sequence and backward acquisition times without mutating anchors. Do not use wall time, source PTS, UI repaint time or elapsed time without a new observation to fabricate stability. Mark processed sequence/time before interval skipping so stale frames cannot later be accepted.

At the first eligible observation, anchor the candidate and count one. On a material difference from that fixed candidate, replace candidate and restart its timer/count. Otherwise increment count; never move the anchor during a stable run (prevents slow drift). A gap >500 ms restarts the candidate before counting stability. Once elapsed >=250 ms and count >=3, compare current pixels with last-emitted anchor. If first stable output or materially different, emit an owned crop of the current frame and update emitted anchor to exactly that crop's pixels. Otherwise emit nothing. Continuous change has no forced timeout emission. A->B->A emits A again after B was emitted and A stabilizes. Settings/configuration changes clear all state. Count/signature storage stays bounded during arbitrarily long unchanged input.

## Small native debug UI

`regions_debug --demo` uses generated owned frames with visible mock chrome, letterbox, video and changing text-like blocks, without WGC. `--help` opens no window/capture. Native mode requires explicit PID and optional HWND with the existing capture CLI's executable/PID/window checks; no automatic search, reconnect or target switch. Do not execute native game mode this session without fresh game-target confirmation.

Use one Win32 window and `StretchDIBits` aspect-fit preview. Show keyboard instructions/status outside the image. Initial/frozen preview: drag video-content rectangle, Enter accepts; then drag up to three regions inside the calibrated content, Enter resumes detection. `C` freezes current frame and restarts calibration; `R` freezes for replacement region selection using valid current content; Backspace removes the last region; Escape exits. After live usability feedback, the debug UI requires at least one region before starting; the portable core still accepts an empty configuration. Turkish stage banners, region counts and a native action button make each transition explicit. Both button and Enter reject incomplete selection. Immediate thumbnails are labelled selection previews until each region produces a stable update; they are not OCR results. Selection drags outside the displayed image/content are rejected or consistently clamped; invert the same aspect-fit transform used by painting, including viewport offsets, and normalize in source coordinates. Preview resize alone does not invalidate source calibration. Captured dimensions/session change does invalidate calibration and clears displayed output; explicit reselection is required even after an aspect-preserving resize. Same-size video layout changes require manual `C`; they cannot be detected reliably.

During selection retain exactly one immutable frozen frame; release live previews promptly. Keep pumping capture as needed, discard new data during editing, and invalidate a frozen edit if newly observed capture dimensions/session differ. On resume release frozen frame. Native source, UI and pipeline share the owner thread; a short timer pumps capture, while sample gating bounds detector work. Report stable-event count/region index/generation and crop preview without OCR text or screenshot persistence. No game input, disk settings, automatic PNGs or network work.

Live feedback showed that stable snapshots could be mistaken for stalled acquisition. The diagnostic UI now displays separate live and last-stable cards per region. Live cards sample directly from mapped source rows at a 100 ms acquisition-time cadence, independently of detector eligibility. At most six 140x110 BGRA thumbnails are retained; no full-size crop allocation is needed for display refresh. Editing cards are explicitly frozen. Session/configuration/geometry invalidation clears both sets. Last-stable cards update only on genuine detector events. Diagnostics report actual frame sequence progress at most every five seconds, not decoded FPS.

## Acceptance and verification

1. Debug/Release ordinary CTest pass with assertions/checks active; core-only build includes portable M3 tests. Ordinary tests never start capture or show UI.
2. Portable tests cover content offsets/chrome exclusion, all borders, padded stride, invalid/overflow crops, retained crop lifetime, three-region cap, budget rejection and transactional invalid configuration.
3. Deterministic synthetic timestamps cover first stable emit, unchanged suppression, noise threshold, small local RGB change above the exact threshold, slow drift, continuous motion, A->B->A, independent regions, duplicate/stale frames, long gaps, reset/reconfiguration/session/resize and empty regions.
4. `regions_debug --demo` provides manual mouse selection and visible cropped results. An explicit opt-in `regions_debug --self-test --run` exercises the same selection handlers and viewport conversion against generated frames in its own window (including resize), without WGC; no separate test executable is required. It is not registered as an ordinary CTest. An app-client-only synthetic screenshot under ignored `artifacts/` is optional visual QA. Do not label demo/owned-window results as PS5 evidence. Test retained-output saturation, reset with retained crops, atomic multi-region drop and retry after release.
5. Record measured synthetic processing time/counters if available, without PS5 latency claims. Record exact blockers for interactive validation; existing M2 sandbox restrictions may still apply. No installs, chiaki modifications, OCR, translation, provider/mobile work, commits or publishing.
