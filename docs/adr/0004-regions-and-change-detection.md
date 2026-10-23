# ADR 0004 - Explicit Content Calibration and Bounded Region Change Detection

Status: implemented and validated with generated data; live-game validation pending. See [M3 verification](../m3-verification.md).
Architecture requested: Astra (`gpt-6-astra`); implementation: explicit Sol. Runtime model identity is not independently exposed to the architect context. Date: 2026-10-24.

## Context

M2 supplies owned BGRA8 SDR frames through the private C17 WGC bridge. Captured dimensions include possible chrome, letterboxing and overlays. Existing normalized regions map dimensions supplied by callers, but neither identify video content nor crop pixels. M3 must supply useful bounded visual updates without making OCR/provider decisions or disturbing TV/controller gameplay.

## Decision

Add a portable single-owner-thread region pipeline and a small native Win32/GDI debug application using installed libraries. The user explicitly calibrates a content rectangle on a frozen captured preview, then chooses up to three rectangles relative to that content. No automatic content inference or implicit full-frame calibration. Map with existing normalized floor/ceil rules; crop with checked stride/bounds arithmetic into immutable owned BGRA frames.

Use full-resolution RGB comparison rather than sparse sampling, so sampling cannot hide a small subtitle edit. Compare against a fixed candidate anchor, require multiple observations across a stability interval, and suppress output resembling the last emitted state. Default thresholds are a 16-level per-channel delta affecting at least 0.1% of region pixels, a 100 ms sampling interval, and at least three observations spanning 250 ms. A gap exceeding 500 ms restarts stability. These are adjustable engineering defaults, not measured subtitle/OCR accuracy guarantees. Continuous motion may emit nothing; no timeout forces unstable work downstream.

Bound aggregate output crops to 40 MiB and two packed RGB signatures to 64 MiB; reject oversize configurations. Return at most three updates synchronously, with no internal output queue or worker. Weak-reference tracking caps outstanding emitted allocations at three and 40 MiB across reset/reconfiguration. If a whole eligible batch cannot fit, drop it atomically without acknowledging its emitted anchors and retry on later input. The debug consumer releases its previous batch before processing another. Transient copies, source frames and standalone crop-helper allocations are additional to pipeline limits.

## Identity, Time and Lifetime

Configuration binds to one source session and exact captured dimensions. Every successful configuration creates a checked new generation. Session/dimension change invalidates calibration and old outputs; reselect explicitly. Same-size content-layout changes require manual recalibration. Preview viewport changes only affect the display transform.

Use host monotonic acquisition timestamps and increasing frame sequence for observation gating/stabilization. Ignore duplicate/stale input; elapsed time without new frames never proves stability. Preserve source timestamps on crops but never interpret them as PS5 capture time. Each emitted crop carries region index, source bounds, generation and inherited frame identity. A crop outlives source shutdown and pipeline reset. Future downstream consumers must reject stale session/generation results.

## Alternatives and Tradeoffs

- Native Win32/GDI avoids new GUI/runtime dependencies. Frozen selection is smaller and more deterministic than dragging over moving frames, but remains a diagnostic UI.
- Automatic black-bar/chrome detection can misclassify dark game scenes; explicit calibration is the trustworthy M3 baseline.
- Sparse samples or small thumbnails cost less but can erase localized glyph changes. Full-resolution comparison has bounded but measurable CPU/memory cost.
- Exact image hashes trigger on harmless noise and do not express stabilization. Tolerant comparison suppresses noise but can miss subthreshold changes; moving backgrounds within the ROI can prevent stable output.
- Persistent calibration, background workers, OCR and provider logic are deferred. No modification to external chiaki-ng or the C bridge is required.

## Validation and Scope

The implementable API, file split, numeric defaults, UI controls and acceptance checks are in [M3 plan](../m3-plan.md). Validate portable geometry/lifetime/detector behavior in Debug, Release and capture-OFF builds. Keep native UI/owned-window capture tests opt-in and distinguish synthetic evidence from PS5 evidence. Live game capture requires fresh confirmation of the intended target. No installation, account/game-input changes, upstream modifications, commits or publishing are authorized by this ADR.
