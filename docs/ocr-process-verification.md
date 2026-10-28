# Windows OCR Process Adapter Verification

Date: 2026-10-28. Status: implementation and controlled-process verification passed. The user separately authorized step 2 of [the OCR plan](ocr-plan.md): Windows CLI provider and controlled fake-child tests. Real engine provisioning, fixture recognition and UI integration are later steps.

## Scope and Routing

The existing [ADR 0005](adr/0005-local-ocr-orchestration.md) remains the architectural basis. Focused [Windows process/I/O architecture](ocr-process-design.md) was explicitly routed to `gpt-6-astra`; provider implementation to `gpt-6.1-sol`; a separately configured Sol tester owned the fake executable and tests. A separate configured Sol reviewer performed read-only review. Routing/configuration does not independently attest the runtime model identity.

No engine/model download, installation, PATH change, live capture, image export, account change, game input, commit or push is authorized by this step. Tests use a repo-built fake executable and synthetic files only. No OCR accuracy or translation latency claim follows from process tests.

## Ownership and Cancellation

The provider is worker-owned and keeps child, job, pipes, events, buffers and pending I/O state local to one invocation. The focused design uses a single-thread overlapped named-pipe pump, with simultaneous bounded stdin/stdout/stderr progress rather than blocking write-all-then-read or detached I/O helpers.

Cancellation must terminate the owned child job and reap pending operations before releasing their `OVERLAPPED` structures or buffers. `CancelIoEx` requests cancellation and does not itself establish completion. Bounded shutdown claims apply to an unresponsive child on a functioning local Windows pipe/kernel subsystem; Windows does not provide an absolute finite cancellation guarantee under a kernel/driver malfunction. See [Microsoft cancellation guidance](https://learn.microsoft.com/en-us/windows/win32/fileio/canceling-pending-i-o-operations) and [CancelIoEx lifetime requirements](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex).

## Results

| Final configuration | Result |
| --- | --- |
| Debug, capture ON / OCR ON | PASS, 19/19 |
| Release, capture ON / OCR ON | PASS, 19/19 |
| Debug, capture OFF / OCR ON | PASS, 5/5 |
| Debug, capture OFF / OCR OFF | PASS, 4/4 |
| Independent read-only Sol review | No remaining verified actionable finding |

The coordinator executed all four final configurations, including their builds. Builds reported no compiler warnings; `git diff --check` found no whitespace errors. Worker/tester checks were additional implementation evidence, not substituted for the final matrix. Release tests use active throwing checks. Ordinary CTest uses only the fake executable, synthetic model configuration and generated frames; it does not capture the desktop or contact a console. The new test has a 120-second outer watchdog.

Controlled cases cover complete binary PGM delivery including padded source stride, fixed English/PSM 6/7/11 arguments, spaced Unicode executable/model paths and trailing separators, exclusion of an unrelated inheritable handle, empty and multibyte UTF-8 success, invalid UTF-8, missing executable/model, relative paths and unsupported PSM, nonzero exit, zero exit before full input delivery, exact/+1 stdout/stderr limits, simultaneous stderr/stdout backpressure before reading a 4 MiB input, no-output/hung-input timeout, manual cancellation, scheduler shutdown during blocked input, and owned descendants retaining pipe handles. The successful-root-exit case consumes all input and emits text before exiting while its descendant holds stdout/stderr, proving the normal root-exit job/drain path as well as failure cleanup. Synchronization uses named readiness/release events and retained process handles, not sleep-based scheduling assertions. Fake children intentionally sleep indefinitely only to model unresponsive processes that the provider must terminate.

Review found and resolved a Win32 edge case: a successful zero-byte pipe read can result from a peer's zero-byte write and does not establish EOF. The adapter keeps reading until a broken/disconnected pipe result; regression cases issue zero-byte writes after complete PGM EOF, then verify preserved stdout text and continued stderr overflow accounting. See [Microsoft ReadFile semantics](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-readfile). Test refinement also ensured a descendant actually inherited stdio and that the normal root-exit path was exercised independently of early-input failure cleanup.

Not every Win32 allocation/startup failure was fault-injected. Model-file presence is checked, but a present corrupt/incompatible model cannot be distinguished reliably from other nonzero engine exits without an actual engine; it maps to `process_failure`, with raw diagnostics discarded. Test durations are not OCR latency measurements. [Portable scheduler verification](ocr-core-verification.md) records the preceding step.

## Build and Use Boundary

`COMPANION_BUILD_WINDOWS_OCR` defaults to OFF and is independent of `COMPANION_BUILD_WINDOWS_CAPTURE`. Enabling it builds `companion_windows_ocr` and, with testing enabled, `ocr_fake_child` and `tesseract_cli_provider_tests`. It does not install or bundle an OCR engine and is not wired into the region UI.

```powershell
cmake --preset debug -DCOMPANION_BUILD_WINDOWS_OCR=ON
cmake --build --preset debug
ctest --preset debug
# Repeat with the release preset.
cmake -S . -B build/portable -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DCOMPANION_BUILD_WINDOWS_CAPTURE=OFF -DCOMPANION_BUILD_WINDOWS_OCR=ON
cmake --build build/portable
ctest --test-dir build/portable --output-on-failure
# Set both adapter flags OFF to verify the portable-only configuration.
```

The final local Debug/Release caches have OCR ON; `build/portable` ends with capture OFF / OCR ON. A fresh configure still defaults OCR OFF. `TesseractCliOptions` requires explicit absolute local executable and tessdata paths; no PATH search, shell invocation or automatic engine selection occurs. Options use fixed `eng` and PSM 6, 7 or 11. Production callers construct/use/destroy the provider on the scheduler worker. Engine supply was not part of this step; the later [step 3 verification](ocr-engine-verification.md) records the now-selected pinned local bundle/model.

Later [step 3 results](ocr-engine-verification.md) separately verify a pinned Tesseract/Leptonica bundle, English model and generated PGM fixtures, with [provenance and hashes](ocr-engine-manifest.json). Real-game readability, brief subtitles, sustained performance, UI integration, translation and end-to-end latency remain outside these results.
