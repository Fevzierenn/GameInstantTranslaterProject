# Frame Ownership and Backpressure

## Why This Project Needs Them

A decoder produces frames faster than OCR and translation may consume them. Its `AVFrame` or capture surface may belong to a reusable native pool. Keeping a pointer after that owner returns the storage can show a newer image unexpectedly or access freed memory.

## How Ownership Works Here

[`Frame::copy`](../../src/core/frame.cpp) validates the dimensions, stride and total size before copying pixels into private immutable storage. A `shared_ptr<const Frame>` keeps that storage alive until its final owner releases it. Modifying the caller's original bytes cannot affect the stored image. Row padding is preserved: the mock's two BGRA pixels need eight meaningful bytes, but each row occupies twelve bytes.

Stopping or destroying [`MockFrameSource`](../../src/adapters/mock/mock_frame_source.cpp) releases source-owned references. It cannot invalidate a frame still held by a consumer. Conversely, stop must not wait for every consumer to release its frame, because a consumer may deliberately retain it for inspection.

## How Backpressure Works Here

The latest-frame slot has capacity one. A newer pending frame replaces the previous pending frame and increments a replacement counter. The mock also tracks at most three outstanding frame allocations. If every allocation is still retained, `pump()` returns false and increments a capacity-drop counter; releasing a consumer frame lets production resume.

This keeps work bounded and favors current information. A queue preserving every frame would deliver increasingly old subtitle images when processing is slow. Dropping stale work trades completeness for freshness. Later dialogue stabilization must account for brief text that could otherwise be missed.

## Alternatives and Common Mistakes

- Reusing a borrowed native buffer without retaining/copying it breaks lifetime guarantees.
- `const` on a pointer does not eliminate a separate writable alias; copying does here.
- Copying a running source duplicates its session/sequence identity, so copy/move operations are deleted.
- Treating padded rows as tightly packed misaddresses pixels. Cropping must use stride.
- One bounded queue does not bound memory if another stage retains unlimited frames or crops.
- A reference-counted pointer protects lifetime, not source-method thread safety.

## Performance Implications

Copying full images consumes memory bandwidth; GPU-to-CPU readback can add synchronization costs. The tiny mock intentionally measures neither. A future adapter can retain native reference-counted storage or reuse a bounded pool after profiling, provided the public lifetime remains valid. Measure copy/readback, queue delay and downstream processing separately. Session and region generations prevent an old result from updating a newer view.
