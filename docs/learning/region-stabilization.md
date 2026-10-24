# Content Geometry and Temporal Stabilization

## Why Calibration Comes First

A captured application window can include a title bar, letterboxing and temporary notifications. OCR coordinates must describe video content, rather than assume every captured pixel belongs to the game. M3 explicitly selects a content rectangle, then up to three rectangles relative to it.

The portable pipeline maps content against frame dimensions, maps regions against the resulting integer content rectangle, then adds its offset. Floor the starting edge and ceil the ending edge so fractional coordinates cover their intended pixels. Cropping must use source row stride, not `width * 4`, to address each input row. Output rows are tightly packed and immutable; their metadata retains the source session, sequence and timestamps.

Preview scaling is a separate transform. Aspect fitting introduces offsets, so mouse coordinates must invert the same viewport transform used for painting. Resizing the preview changes that transform; changing captured dimensions invalidates calibration. A game moving its interface inside an unchanged window requires manual recalibration.

## How Stability Differs from Change

A changed image is not necessarily ready for OCR. Subtitle fades, transitions and animation can produce several intermediate images. The region pipeline observes eligible frames at a bounded cadence, compares every pixel's RGB channels against a fixed candidate anchor and waits for several similar observations across a minimum interval. Alpha and row padding do not participate.

Once stable, the current image is compared with the last emitted anchor. An unchanged region produces no new crop. A later return from A to B to A produces another A after it stabilizes, because the last emitted state is B. Each region has independent candidate and emitted state.

Keeping the candidate anchor fixed matters: updating it after every small difference can accept an arbitrarily large slow drift. A long observation gap starts stability again. Wall time passing without new frames does not establish stability. Duplicate sequences and backward timestamps cannot manufacture extra observations.

## Tradeoffs and Common Mistakes

- Exact hashes respond to every compression artifact; tolerant RGB comparison can suppress noise but can miss subthreshold text changes.
- Sparse samples and thumbnails reduce work but may omit a small glyph. Full-resolution comparison avoids that sampling failure at a CPU/memory cost.
- Moving backgrounds can prevent stabilization. A forced timeout would send unstable pixels downstream; M3 deliberately has none. Brief subtitles may disappear before becoming stable.
- Region configuration is tied to a source session, dimensions and generation. Later asynchronous results must match all applicable identities before display.
- A bounded queue does not bound retained output. The pipeline tracks up to three outstanding crops across resets and admits an eligible batch atomically; consumers must release old outputs to allow progress.

## Performance Interpretation

The display cadence and downstream-work cadence serve different purposes. A live region thumbnail can refresh from every eligible new frame while the detector withholds unstable work. Holding only the last stable crop can look like broken capture during motion. The debug UI therefore labels live and last-stable cards separately; direct stride-aware sampling keeps display thumbnails bounded without copying each full region. Live refresh must not manufacture extra OCR candidates or stable events.

The initial 100 ms cadence, 250 ms stability interval and RGB thresholds are engineering defaults, not measured OCR accuracy or end-to-end latency guarantees. Detection scans selected regions; cropping allocates only for newly stable updates with available output capacity. Measure host processing and crop work separately from capture, PNG encoding and future OCR/translation. Synthetic tests establish behavior, not PS5 performance.

See [ADR 0004](../adr/0004-regions-and-change-detection.md) and the [implementation specification](../m3-plan.md).
