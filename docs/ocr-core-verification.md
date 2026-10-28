# Portable OCR Scheduler Verification

Date: 2026-10-28. Status: portable implementation and verification passed. User authorization covers step 1 of [the OCR plan](ocr-plan.md): portable contracts, scheduling and deterministic fake-provider tests. This is not real-engine OCR, UI integration or PS5 recognition evidence.

## Scope and Routing

The existing Astra design in [ADR 0005](adr/0005-local-ocr-orchestration.md) is the implementation basis. Implementation is explicitly routed to `gpt-6.1-sol`; a separate configured Sol reviewer performs read-only review. Routing/configuration is not independent runtime model attestation. A turn interruption ended the initial agent contexts; their source files were preserved and a new explicitly routed Sol worker resumed the incomplete test work.

No engine/model download, dependency installation, account change, live capture, game input, commit or push is part of this slice. No application window is launched for its deterministic tests.

## Contract and Limits

- The portable boundary contains no Windows, COM, Qt, FFmpeg or Tesseract types.
- Owner-thread controls consume a moved stable-region batch, convert synchronously to immutable packed grayscale and release consumed crop references before returning. Callers must separately release any external crop aliases before the next `RegionPipeline::process()` call.
- One worker constructs, uses and destroys the provider. Scheduling retains at most one active invocation, one latest pending image per region (at most three regions), and one terminal result mailbox. The owner drains the mailbox before another dispatch.
- Grayscale allocations have a separate aggregate 20 MiB ledger, including active, pending and temporary reservations across invalidation. This is not a whole-process memory cap.
- Session, generation, OCR epoch, region and sequence identify work. Invalidation and supersession reject obsolete completions. Failed visual states do not automatically retry.
- Success text must be bounded valid UTF-8; normalize line endings and surrounding ASCII whitespace only. Dedup compares the immediately preceding accepted successful text per region/epoch, including empty text.
- Shutdown is cooperative: request shutdown, keep the UI responsive while checking completion, then destroy/join. Providers must bound their construction, cancellation, cleanup and destruction; a stop token cannot force an arbitrary blocked provider to exit. The later Windows adapter must separately prove child/pipe termination guarantees.

## Results

| Check | Result and evidence |
| --- | --- |
| Debug configure/build/CTest | PASS, 18/18; explicitly routed Sol worker reported final run |
| Release configure/build/CTest | PASS, 18/18; coordinator executed final run |
| Capture-OFF Debug configure/build/CTest | PASS, 4/4; coordinator executed final run in `build/portable` |
| Independent read-only Sol review | No remaining verified actionable finding after fixes; reviewer did not run a separate build |
| Real engine/model/PS5 OCR | NOT RUN; prerequisites and later scope remain outstanding |

Final builds reported no compiler warnings. Release checks use explicit throwing assertions rather than disabled `assert` calls. CTest gives the new asynchronous test an outer 120-second timeout; synchronization uses gates, observable mailbox state and watchdog guards rather than sleep-based timing assertions. These durations and synthetic test execution times are not OCR latency measurements.

The fake-provider suite verifies padded-stride integer grayscale conversion and metadata, worker construction/destruction affinity, pending replacement, active supersession/cancellation and late rejection, one-mailbox dispatch gating, round-robin service across all three regions, session/generation/epoch invalidation including a completion already posted before reset, region reuse and repeated sequences, A/A and A/B/A dedup, empty/text/empty, error/same-text recovery, CR/CRLF and outer ASCII whitespace normalization, valid Unicode preservation, invalid UTF-8 and output limits, image allocation failure, no implicit retry, provider-retained allocations and aggregate budget across resets, owner-thread control checks, fixed startup-failure status and cooperative blocked-gate shutdown. An actual `RegionPipeline` regression admits successive three-region stable batches while OCR remains active, with all consumed crops expired before the next processing call.

Review found and resolved one production accounting race: grayscale storage must be deallocated before its ledger reservation becomes available, avoiding transient over-admission on the other thread. Two test-harness races were also fixed: notify the provider gate when enabling shutdown release even if cancellation was already requested, and wait for cancellation callback observation instead of assuming callback registration preceded call-count publication. Final review confirmed all three fixes. Generic image allocation failure is injected before image construction; no global allocator or vector-deallocation hook was added solely for the review finding.

Historical M3 results are recorded separately in [M3 verification](m3-verification.md). The UI was not changed and its opt-in desktop self-test was not rerun for this slice.

The later Windows process adapter and controlled process supervision tests are verified separately in [step 2 results](ocr-process-verification.md); [step 3](ocr-engine-verification.md) records pinned engine/model provenance and actual generated-fixture recognition. UI text display, live PS5 readability, brief-subtitle behavior, translation and end-to-end latency remain unverified or unimplemented.
