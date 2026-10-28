# Session Handoff

Checkpoint: 2026-10-28. User-approved OCR steps 1 and 2 are implemented and verified: portable scheduler and Windows CLI adapter with controlled fake-child tests. Architecture was routed to Astra; implementation, testing and independent review to Sol. The user authorized committing/pushing this checkpoint and continuing to step 3. Push awaits a confirmed remote URL: this checkout has no remote and connected GitHub search found no matching repository. OCR design remains in `0fe3af3`. Read this handoff first and replace stale state rather than append transcripts. Never record secrets.

## Accepted Direction

Windows-first Turkish PS5 translation; mobile later. Preserve TV/controller gameplay. Keep chiaki-ng external and core independent of platform/provider APIs. [Architecture](task-1-architecture.md), [ADRs](adr/).

## Completed and Verified

- M0: user-reported 30+ minutes, controller restart and secondary-account streaming passed; isolation is not universally guaranteed. [Evidence](m0-status.md).
- M1/M2: portable C++20 core/private C17 WGC bridge. Live trial: 245 frames/5.01 seconds and valid 1920x1080 PNG; not decoded FPS or translation latency. [Results](m2-verification.md).
- M3: calibration, three regions, owned crops, stabilization, Turkish controls and independent live/last-stable cards. Debug/Release-candidate CTest 17/17 each; UI tests 40 observations/3 events. Capture-OFF previously 3/3. Reviews found no actionable bug. User confirms live updates and tentatively reports the stable transition worked; accuracy/performance remain unmeasured. [Verification](m3-verification.md).
- OCR design: Astra proposed offline Tesseract CLI, one worker, latest pending input per region, stale-result rejection and a separate 20 MiB grayscale budget. Release all pipeline crop references before the next processing call to avoid three-region admission starvation. [ADR 0005](adr/0005-local-ocr-orchestration.md), [plan](ocr-plan.md).
- Portable OCR step 1: contracts, worker-owned provider factory, bounded latest-per-region scheduler, immutable grayscale ledger, identity invalidation, UTF-8 normalization and previous-success text dedup are implemented. Debug 18/18 (Sol worker), Release 18/18 and capture-OFF Debug 4/4 (coordinator) passed. Independent read-only Sol review confirmed accounting and test-harness fixes; no remaining verified actionable finding. Generated/fake-provider evidence only; [verification](ocr-core-verification.md).
- Windows OCR step 2: opt-in `companion_windows_ocr`, hidden owned child/job, bounded concurrent pipe pump, deadline/cancellation and typed safe failures. Coordinator final matrix: Debug/Release OCR ON 19/19 each; capture OFF/OCR ON Debug 5/5; both adapters OFF Debug 4/4. Independent Sol review found no remaining verified actionable issue after zero-byte-read fix and descendant-test refinement. Controlled fake executable only; [design](ocr-process-design.md), [verification](ocr-process-verification.md). OCR defaults OFF in fresh CMake configurations; current Debug/Release caches enable it, and `build/portable` ends capture OFF/OCR ON.

## Exact Next Step

Step 3 of [the existing plan](ocr-plan.md) is authorized; implement the opt-in generated-fixture harness and settle engine supply: choose an approved, versioned local Windows executable/DLL bundle and English model, record provenance/hashes and matching DLL inventory, verify `--version`/`--list-langs`, then run generated English fixtures through the adapter. No dependency download/installation has been performed; the exact supply route is not yet selected. Do not repeat research or account setup. [Research](ocr-feasibility.md) documents the previous missing prerequisites: Tesseract not found in checked locations; Windows OCR factory activation alone does not establish supported usable OCR. The user offered an active console screen when needed; this was not used and does not identify a confirmed future capture target. A console is unnecessary for generated engine fixtures.

Real-engine OCR, UI integration, translation and mobile remain unimplemented/unverified. Core shutdown is cooperative: callers request stop and await completion before UI-thread destruction; providers must bound startup, cancellation and destruction. Windows child/pipe cleanup is verified against controlled unresponsive children on a functioning local Windows subsystem, not an absolute guarantee under kernel/driver malfunction. Do not claim OCR accuracy or latency.

Local Git-history backups are kept under ignored `build/session-backup/`; they include committed history only, excluding ignored `.env`, media and logs. These local backups do not protect against disk loss and have not been uploaded.

## Session Rules and Limits

Communicate in Turkish; engineering files in English. OCR architect/explorer explicitly routed to Astra/Sol; runtime identities were not independently exposed. Public handoff summaries: `tools/watch-agents.ps1`. [Agent guide](agent-workflow.md).

Build/test: `cmake --preset debug`, `cmake --build --preset debug`, `ctest --preset debug` (also `release`). Demo: `.\build\release\regions_debug.exe --demo`.

Leave the existing debug tool open; check processes before relaunching. Computer Use runtime is unavailable. Do not repeat validated account setup/screenshots. Game/machine details remain in ignored `.env`; never print it. Push is authorized once its destination is confirmed; no game input, capture export or account/upstream change. Keep engine supply isolated and explicit, without a system-wide install or PATH modification. Keep logs/media ignored. Moving backgrounds can prevent stabilization; source session/dimension changes require recalibration. Codec/numeric stream settings remain unverified.

