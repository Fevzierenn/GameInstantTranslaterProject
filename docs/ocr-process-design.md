# Windows OCR Process Supervision

Status: step 2 implemented and controlled-process tests passed, 2026-10-28; [verification](ocr-process-verification.md). This refines [ADR 0005](adr/0005-local-ocr-orchestration.md), without changing provider selection or authorizing engine provisioning. Architecture explicitly routed to `gpt-6-astra`; runtime identity is not independently attested. OS contracts below are documented behavior; measured synthetic evidence is labelled separately in the verification report.

## Decision and Ownership

Use one worker-owned pump with three local overlapped named pipes. Do not introduce synchronous pipe helper threads: cancelling those adds races and joins without a stronger completion guarantee. Core remains unchanged. The Windows provider owns options, process/job handles, pipe endpoints, events and outstanding I/O storage. Each invocation owns at most one child and one pending operation per pipe. Construction/destruction outside an invocation must not launch or wait for a process.

Options are explicit absolute executable/tessdata paths, fixed English model and PSM 6, 7 or 11. Keep the production command fixed; no arbitrary arguments or fake-child modes in the public provider API. No image, text or stderr persistence.

## Startup

1. Check stop/deadline, checked image dimensions and packed byte count. Check executable/model availability without loading their contents. Missing executable or `eng.traineddata` is `unavailable`; malformed options/input is `invalid_input`.
2. Create unique local byte-mode named pipes with `FILE_FLAG_FIRST_PIPE_INSTANCE`, `PIPE_REJECT_REMOTE_CLIENTS`, noninheritable overlapped parent endpoints and synchronous inheritable child endpoints. Open the paired local client; handle `ERROR_PIPE_CONNECTED` on connection. No server thread or remote pipe path is needed.
3. Create a private job with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. Use explicit `lpApplicationName`, a mutable command line with standard Windows CRT argument escaping, and `STARTUPINFOEX` with a restricted three-handle inheritance list. Those three handles must be inheritable and `bInheritHandles` must be true. Quote every argument; double backslash runs before embedded quotes and closing quotes as required.
4. Start hidden and suspended (`CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT`). Assign the child to the job before resuming it; prohibit breakaway. Ownership/assignment/resume failure is `process_failure`; terminate the suspended root directly if assignment failed. Close parent copies of child pipe handles immediately after creation. Close the initial thread handle after resume.

## Pump and Terminal Results

Each pipe has stable `OVERLAPPED` storage, a dedicated manual-reset event and a buffer no larger than 16 KiB. Track immediate completion separately from `ERROR_IO_PENDING`. Reuse storage only after completion is consumed. Stream a small PGM header followed by existing immutable grayscale pixels, handling partial writes; close stdin after the final completed write. Never call `FlushFileBuffers`.

Service each stream fairly, at most one chunk/completion per iteration, then check cancellation and the monotonic deadline. Wait on cancellation, the root process and pending pipe events with a deadline-derived timeout. The stop callback only signals its event; destroy/unregister the callback before closing that event. Remove already-observed root exit from subsequent wait sets to avoid spinning.

Retain at most 64 KiB stdout; count and discard at most 16 KiB stderr. The first byte beyond either limit yields `output_limit`; exact limits are permitted. Simultaneous reads and writes prevent output backpressure from deadlocking stdin delivery. Raw diagnostics never enter a result or log.

On root exit, terminate the owned job to remove descendants holding inherited pipe handles. Cancel unfinished stdin and drain outputs to EOF within the original deadline. A root exit is not an EOF guarantee. Success requires zero root exit code, complete input delivery, EOF on both outputs and valid UTF-8. Incomplete input or nonzero exit is `process_failure`; invalid UTF-8 is `invalid_output`. A present but corrupt model cannot reliably be identified from exit status alone: report `process_failure`, without parsing diagnostics into a model-specific claim.

Freeze the first observed terminal failure (`cancelled`, `timeout`, `output_limit`, or process/I/O failure); cleanup cannot overwrite it. All failures return empty text. Allocation exhaustion is `resource_limit`. Define and test simultaneous-ready precedence in implementation, with stop/deadline checked before processing a new successful completion.

## Cleanup Guarantee

On cancellation, timeout or failure: stop issuing I/O, terminate the owned job, call `CancelIoEx` for every pending operation, and reap each operation before freeing its buffer/`OVERLAPPED`, event or endpoint. `ERROR_NOT_FOUND` from cancellation does not replace completion bookkeeping. Completion can report success, cancellation or another error. Never detach threads, leak pending operation storage deliberately, or free it when a cleanup timer expires. Apply this invariant to startup failures and exceptions too; RAII alone must not close an endpoint while its I/O storage is being destroyed.

The guarantee is bounded behavior against unresponsive children and pipe-holding descendants on a functioning local Windows pipe subsystem. Windows does not guarantee cancellation completion under kernel/driver malfunction. A timer cannot safely turn that into an absolute bound; documentation and test claims must preserve this limitation. Normal root-exit draining remains constrained by the recognition deadline; cancellation completion is reaped safely afterward.

## Controlled Tests and File Ownership

- Provider implementation: `include/companion/windows/` contract and `src/adapters/windows/tesseract_cli_provider.cpp`; opt-in CMake wiring belongs to the implementation owner.
- Tests: repository-built fake CLI child plus adapter tests under `tests/`; no real engine, desktop capture, installation or OCR-quality claims.
- Architecture owns this note. Coordinator owns milestone/status/verification updates; independent reviewer checks lifetime and handle invariants.

The fake child accepts the real CLI argument shape. Test fixture tessdata directory names select its behavior; create a harmless dummy `eng.traineddata`. Derive unique named rendezvous events from a per-test fixture identifier. The fake child signals readiness and waits for a release event where required; the test opens/waits for these events. This needs no production test-only options or extra inherited handles. Readiness assertions use bounded event waits; timeouts are failure guards, not sleep-based scheduling assumptions.

Cover valid/empty/invalid UTF-8, missing files, paths with spaces/Unicode/trailing separators, early exit, nonzero exit, exact/+1 output limits, stderr-before-stdin backpressure, hung stdin/no output, stop after ready, deadline after ready, scheduler shutdown after ready, and root exit with a descendant retaining pipes. For the hung-input case use an image larger than pipe capacity. Test child exit/descendant disappearance using retained synchronization process handles rather than a later PID lookup. A fake child may publish its synthetic PID through the test rendezvous; never publish user process data. Verify cancellation/deadline complete within generous finite test watchdogs and record them as controlled-process evidence only. Exercise Debug, Release and capture-OFF configurations.

## Primary OS References

- [Overlapped named-pipe state machine](https://learn.microsoft.com/en-us/windows/win32/ipc/named-pipe-server-using-overlapped-i-o): immediate/pending completion and event handling.
- [CancelIoEx](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex): cancellation is a request; storage remains live until completion.
- [Cancellation limitations](https://learn.microsoft.com/en-us/windows/win32/fileio/canceling-pending-i-o-operations): driver support and synchronous cancellation races.
- [Process attribute list](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-updateprocthreadattribute): restricted inherited handles.
- [Job objects](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects): child ownership and termination scope.
