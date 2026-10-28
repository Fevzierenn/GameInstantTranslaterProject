# Session Handoff

Checkpoint: 2026-10-28. OCR steps 1-4 are implemented and verified on generated content, including source-text/status UI integration. Earlier local checkpoints: `0cf9178` (steps 1/2), `7261b08` (step 3). This UI checkpoint includes the updated handoff. Local commits are authorized; push remains explicitly deferred and no remote is configured. Astra architecture and Sol implementation/review routing is not runtime identity attestation. Read this handoff first; never record secrets.

## Accepted Direction

Windows-first Turkish PS5 translation; mobile later. Preserve TV/controller gameplay. Keep chiaki-ng external and core independent of platform/provider APIs. [Architecture](task-1-architecture.md), [ADRs](adr/).

## Completed and Verified

- M0: user-reported 30+ minutes, controller restart and secondary-account streaming passed; isolation is not universally guaranteed. [Evidence](m0-status.md).
- M1/M2: portable C++20 core/private C17 WGC bridge. Live trial: 245 frames/5.01 seconds and valid 1920x1080 PNG; not decoded FPS or translation latency. [Results](m2-verification.md).
- M3: calibration, three regions, owned crops, stabilization, Turkish controls and independent live/last-stable cards. Debug/Release-candidate CTest 17/17 each; UI tests 40 observations/3 events. Capture-OFF previously 3/3. Reviews found no actionable bug. User confirms live updates and tentatively reports the stable transition worked; accuracy/performance remain unmeasured. [Verification](m3-verification.md).
- OCR design: Astra proposed offline Tesseract CLI, one worker, latest pending input per region, stale-result rejection and a separate 20 MiB grayscale budget. Release all pipeline crop references before the next processing call to avoid three-region admission starvation. [ADR 0005](adr/0005-local-ocr-orchestration.md), [plan](ocr-plan.md).
- Portable OCR step 1: contracts, worker-owned provider factory, bounded latest-per-region scheduler, immutable grayscale ledger, identity invalidation, UTF-8 normalization and previous-success text dedup are implemented. Debug 18/18 (Sol worker), Release 18/18 and capture-OFF Debug 4/4 (coordinator) passed. Independent read-only Sol review confirmed accounting and test-harness fixes; no remaining verified actionable finding. Generated/fake-provider evidence only; [verification](ocr-core-verification.md).
- Windows OCR step 2: opt-in `companion_windows_ocr`, hidden owned child/job, bounded concurrent pipe pump, deadline/cancellation and typed safe failures. Coordinator final matrix: Debug/Release OCR ON 19/19 each; capture OFF/OCR ON Debug 5/5; both adapters OFF Debug 4/4. Independent Sol review found no remaining verified actionable issue after zero-byte-read fix and descendant-test refinement. Controlled fake executable only; [design](ocr-process-design.md), [verification](ocr-process-verification.md). OCR defaults OFF in fresh CMake configurations; current Debug/Release caches enable it, and `build/portable` ends capture OFF/OCR ON.
- Real-engine step 3: official release bundle reports Tesseract `5.5.3.20260724`, Leptonica `1.87.0`; pinned `tessdata_fast` 4.1.0 English model. Offscreen generated line/block/blank fixtures passed 3/3 exact normalized matches in both Debug/Release. Coordinator CTest: Debug/Release 23/23 each, capture-OFF/OCR-ON Debug 9/9. Independent Sol review clear after immediate admission-status fix. [Results](ocr-engine-verification.md), [sanitized provenance and all 55 DLL hashes](ocr-engine-manifest.json). No game OCR/translation evidence.

## Exact Next Step

Step 4 is complete; [UI verification](ocr-ui-verification.md) records coordinator Debug/Release CTest 29/29 each, capture-only Debug 19/19 and capture-OFF/OCR-ON Debug 9/9. Explicit fake-provider UI tests and pinned real-engine generated UI checks passed in both Debug/Release; exact text reached the multiline control and async close completed. Independent review found no remaining verified actionable issue. UI accepts paired `--ocr-executable` / `--ocr-tessdata` paths; no flags leaves OCR disabled.

Local gameplay-video validation is complete and found limitations; [results](video-validation.md). Source is 4K AV1; native MF decoding is unavailable, so the optional C17 LibVLC diagnostic uses installed VLC 3.0.8 with explicitly rescaled 1080p output and real callback delivery time (no verified PTS). Five visually referenced stills produced identical Debug/Release results: 1 exact match, 3 empty successes and 1 differing nonempty result. Three 20-second paced runs consumed 555 frames and produced zero stable OCR submissions with unchanged defaults. Do not claim game OCR readiness based on synthetic successes.

Next investigate subtitle OCR preparation/segmentation and moving-background stabilization using these fixed baselines before a live console trial. No tuning was implemented. Debug/Release CTest29/29 each and capture-OFF/OCR-ON/video-ON9/9 passed. Existing user media, valid previews, manual references and safe counters stay ignored/local. Never rerun the retired exploratory vlc_probe.exe.disabled or use invalid MF compressed-sample pseudo-previews; user-reported probe crash was fixed and corrected modes independently reviewed before execution. No new decoder install, media upload or live target capture occurred. Translation/mobile remain unimplemented.

Core shutdown remains cooperative; UI stops admission, invalidates work and services a cleanup timer until the worker completes. Windows cancellation guarantees assume a functioning local pipe/kernel subsystem. No new dependency installation, account change, game input or capture export occurred.

The verified runtime is local/ignored at `build/ocr-dependencies/tesseract-5.5.3/` with `tesseract.exe`, matching DLLs and `tessdata/eng.traineddata`. Original archives, read-only MSI extraction utility and full local reports remain under `build/ocr-dependencies/`. No installer was executed, no registry/PATH/system install changed, and no payload is tracked. These ignored files are not protected by Git backups. Use `ocr_fixture_cli --run --executable <absolute-exe> --tessdata <absolute-directory>`; no automatic discovery. Ordinary CTest never launches the real engine.

Local Git-history backups are kept under ignored `build/session-backup/`; they include committed history only, excluding ignored `.env`, media and logs. These local backups do not protect against disk loss and have not been uploaded.

## Session Rules and Limits

Communicate in Turkish; engineering files in English. OCR architect/explorer explicitly routed to Astra/Sol; runtime identities were not independently exposed. Public handoff summaries: `tools/watch-agents.ps1`. [Agent guide](agent-workflow.md).

Build/test: `cmake --preset debug`, `cmake --build --preset debug`, `ctest --preset debug` (also `release`). Demo: `.\build\release\regions_debug.exe --demo`.

Leave the existing debug tool open; check processes before relaunching. Computer Use runtime is unavailable. Do not repeat validated account setup/screenshots. Game/machine details remain in ignored `.env`; never print it. Push is explicitly deferred; no game input, capture export or account/upstream change. Keep engine supply isolated and explicit, without a system-wide install or PATH modification. Keep logs/media ignored. Moving backgrounds can prevent stabilization; source session/dimension changes require recalibration. Codec/numeric stream settings remain unverified.

