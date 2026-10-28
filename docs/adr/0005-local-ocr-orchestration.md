# ADR 0005 - Bounded Local OCR Behind a Portable Provider

Status: portable orchestration, Windows CLI process adapter and isolated real-engine generated fixtures accepted and implemented on 2026-10-28 after user authorization; UI integration remains proposed. Original design: 2026-10-24. Architecture requested/routed to `gpt-6-astra`; runtime model identity is not independently attested by this document. Implementation, testing and independent review were explicitly routed to Sol; see [portable verification](../ocr-core-verification.md), [process design](../ocr-process-design.md), [controlled-process verification](../ocr-process-verification.md) and [real-engine results](../ocr-engine-verification.md).

The later [ADR0006](0006-subtitle-admission-and-quality.md) supersedes stable-only admission and per-sequence active cancellation only for an explicitly selected experimental subtitle policy. Baseline compatibility remains; [quality results](../subtitle-quality-results.md) distinguish implemented freshness/preparation from proposed temporal consensus.

## Context and Evidence

[Verified repository] M3 emits owned stable `RegionUpdate` crops, with at most three outstanding allocations and 40 MiB across resets. It admits a whole eligible batch atomically. Keeping even one old crop can prevent a new three-region batch. Its live/last-stable previews are independent. [Preliminary user evidence] The live transition appears to work; this is not OCR accuracy or latency evidence.

[Local environment inspection, reported by root] Standalone MinGW 16.1/C++20 and private C17 capture work. The target headers lack `windows.media.ocr.h`; Tesseract is not on PATH or in checked standard installation locations. This is not an exhaustive machine inventory. [Local capability probe, reported by explorer] OCR factory activation succeeded without package identity; this did not create a recognizer, enumerate languages or recognize an image, and does not override the documented desktop deployment requirement. No usable OCR provider/model has been demonstrated.

## Decision

Propose an opt-in, offline English-source OCR slice using a separately supplied Tesseract CLI and `eng.traineddata`, with a portable provider boundary. Turkish translation remains a later slice. English is the first fixture/model choice, not a claim about every game or language. Do not download, install, launch OCR on a live game, or implement this proposal under design authorization.

Use one worker and latest pending work per region. On the RegionPipeline owner thread, convert each emitted crop into a compact owned grayscale input, then release the entire batch and every preview reference to those crops before the next `process()` call. Stable preview rendering must copy into its existing bounded display storage if needed. Worker, pending queue and results never retain a pipeline `FramePtr`. Give grayscale inputs a separate aggregate 20 MiB budget, including active and pending inputs across invalidation; cap pending slots at three and active work at one. With existing configuration limits, one active full-area grayscale input plus one full pending region set fits this budget. Check arithmetic and allocation failures rather than assuming this relationship forever.

Identity includes source session, region generation, OCR configuration epoch, region index and source sequence. New configuration, reset, source/dimension invalidation and shutdown invalidate all work immediately. New stable work for a region supersedes its running job; even a successful obsolete completion cannot update display or deduplication state. Preview frames never trigger OCR. Continued background motion can starve stabilization indefinitely; report waiting for stable content, without forcing OCR on a timer.

The Windows CLI adapter owns child-process creation, pipes, deadlines and cancellation. Use an explicit executable/model path and argument construction without a shell. Stream an in-memory PGM image to stdin; read UTF-8 text from stdout. Drain stdout/stderr concurrently with writing input; never block the UI waiting for a pipe or child. Apply bounded output and terminate only the adapter's own child/job on cancellation, timeout, overflow or shutdown. Do not persist crops, recognized text or raw child diagnostics. Provider and OS types remain outside portable core; the worker never accesses HWNDs, capture COM objects or the source.

## Alternatives

| Provider | Benefit | Cost / decision |
| --- | --- | --- |
| Tesseract external process | Isolates failure; killable deadline; avoids MinGW/C++ library ABI linkage | Per-job startup and image conversion; local executable/model supply needed. First proposed slice; performance unmeasured. |
| Native Tesseract API | Reusable engine; richer layout/confidence outputs | Build/link dependency and memory ownership; in-process cancellation cannot guarantee a hard deadline. Reconsider after CLI measurements. |
| Windows.Media.Ocr | Windows OCR with supported language discovery | Current Microsoft desktop contract requires package identity; this toolchain also lacks the namespace header. Packaging/toolchain work exceeds this slice. Unpackaged activation experiments are not supported-integration evidence. |
| ONNX OCR | Model/provider flexibility | Runtime, model provenance, preprocessing and decoding work; no provisioned stack or measured benefit. Defer. |

The CLI first slice returns text only; boxes/confidence are absent, never fabricated. Optional future tokens must identify crop-relative coordinates and the provider confidence scale. Defaults: `eng`, PSM 6 for a selected block, optional explicit PSM 7 for a single line. PSM 11 is an explicit sparse-text experiment, not automatic detection. Do not add thresholding, scaling, language autodetection or engine switching before fixture evidence justifies them.

## Pros and Cons

The isolated process keeps engine ABI and failures outside core and supports enforceable cancellation. The cost is per-request startup/model loading, grayscale copying and a supervised Windows process adapter. Native engine reuse remains an evidence-driven optimization.

## Consequences

Bounded queues intentionally lose intermediate text under load. Engine failures do not acknowledge text deduplication success. Empty successful text clears the region. Deduplication compares only the preceding accepted text for that region and identity epoch, so A -> B -> A remains three transitions. Normalize CRLF/CR to LF and trim surrounding ASCII whitespace only; preserve case, punctuation, internal spacing and Unicode bytes. Validate UTF-8, with no claimed Unicode normalization or semantic equivalence.

## Risks

No Windows engine bundle/model is provisioned. Startup overhead may exceed useful subtitle latency; motion can prevent stable events, and bounded scheduling can miss brief text. A failed attempt does not automatically repeat an already acknowledged visual state. Cancellation and pipe cleanup require explicit tests; a stop token alone provides no deadline guarantee.

## Validation

Generated line/block/blank fixtures now passed exact normalized matching in Debug and Release with the pinned engine/model. Individual invocation observations are not a sustained throughput, general accuracy or PS5 OCR benchmark. [Implementation plan](../ocr-plan.md) defines completed synthetic/engine checks and later separately authorized UI/live checks. [Feasibility research](../ocr-feasibility.md) preserves dated observations; [the engine manifest](../ocr-engine-manifest.json) records actual supply provenance. This ADR alone does not authorize additional implementation, dependency replacement or publishing.

## Primary References

- [Tesseract CLI manual](https://tesseract-ocr.github.io/tessdoc/Command-Line-Usage.html): language, segmentation and output selection.
- [Tesseract 5.5.3 command manual](https://github.com/tesseract-ocr/tesseract/blob/5.5.3/doc/tesseract.1.asc): stdin/stdout. This reference version is not an installed runtime selection.
- [Tesseract input formats](https://tesseract-ocr.github.io/tessdoc/InputFormats.html): PNM through Leptonica; binary P5 PGM remains a chosen-binary fixture preflight.
- [Microsoft Windows.Media.Ocr](https://learn.microsoft.com/en-us/uwp/api/windows.media.ocr?view=winrt-26100): desktop package identity requirement.
- [Tesseract API examples](https://tesseract-ocr.github.io/tessdoc/APIExample.html): alternative native integration.
