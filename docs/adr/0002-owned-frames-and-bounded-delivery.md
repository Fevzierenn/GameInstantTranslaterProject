# ADR 0002 — Owned Frames and Bounded Latest-Frame Delivery

Status: accepted architecture; mock implementation validated in Task 2.
Architecture owner: Astra (`gpt-6-astra`); mock implementation: Sol (`gpt-6.1-sol`).

## Context / Problem

Decoder and capture surfaces can be recycled immediately after their callback. OCR/translation may be much slower than frame delivery. Borrowed pointers or unbounded queues would create lifetime bugs, growing latency and memory usage.

## Decision

Expose immutable owned CPU BGRA8 SDR frames with checked dimensions, stride, byte count, timestamps, session and sequence metadata. Task 2 copies caller storage to eliminate writable aliases. Keep one pending frame; replacement counts stale work. The mock limits outstanding allocations to three using weak references, dropping new production while all are retained.

Use single-owner-thread, manually pumped pull delivery for deterministic bootstrap tests. No workers or callbacks are present. Stop/cancel clear pending frames without waiting for client-held frames; those may outlive the source. Repeated start while running is a no-op. Restart after stop/cancel/error creates a process-unique session and resets sequence numbering. Source objects cannot be copied or moved.

## Alternatives Considered

- Borrowed pointers: cheap but unsafe once upstream releases/reuses storage.
- Unbounded queue: preserves every frame while accumulating stale work and memory.
- Full GPU/shared-memory pipeline: could reduce copies but adds device lifetime and synchronization complexity before measurements justify it.
- Background mock thread: exercises scheduling but adds timing sensitivity to basic contract tests.

## Pros and Cons

The chosen contract is easy to test and isolates native lifetime. Copies and reference counting have costs; slow consumers deliberately cause drops. The mock bounds allocation count and uses fixed tiny dimensions; it is not a reusable high-throughput buffer pool or evidence of production memory performance.

## Consequences

Real adapters must enforce byte budgets, synchronization, cancellation and resource release appropriate to their platform. A new asynchronous source needs architecture review rather than assuming the mock is thread-safe. Reject stale session/region generations before displaying later processing results. Optional source PTS must carry a valid time base and must not be labelled PS5 capture time without evidence.

## Risks

Callers retaining all three frames intentionally stall new mock production. Region coordinate mapping handles metadata only; no image crop or OCR occurs. No native sanitizer or multithreaded adapter validation has run.

## Validation

`core_tests` checks copied immutable pixels, padded rows, invalid/overflow layouts, normalized regions, replacement/drop recovery, stop/cancel/error/restart and retained lifetime after source destruction. Compile-time type-trait checks prevent source copying/moving. Both Debug and Release CTest runs pass; see [verification](../task-2-verification.md).

