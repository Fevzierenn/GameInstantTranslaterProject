# Session Handoff

Checkpoint: 2026-10-24, M3 region/change-detection implementation validated with generated data; live M3 trial pending. M3 checkpoint is recorded in Git; see `git log --oneline`. Earlier checkpoints: `c98090f`, `0ef5d51` (timestamps rewritten at the user's request). Read this first; replace stale state without transcripts or secrets.

## Accepted Direction

Windows-first PS5 translation into Turkish; Android/iOS later. Keep the player on TV. Use external unmodified chiaki-ng and replaceable providers. Core stays free of Windows/Qt/FFmpeg APIs. [Architecture](task-1-architecture.md), [ADRs](adr/).

## Completed and Verified

- M0: user-reported 30+ minutes of TV gameplay, controller restart and secondary-account streaming passed. PC input separation is functional, not universally guaranteed. [Evidence](m0-status.md).
- M1: C++20 core, immutable frames, bounded mock, lifecycle, region geometry, CLI, tests and agent roles.
- M2: private C17 WGC bridge and C++20 source/CLI. [Results](m2-verification.md), [ADR 0003](adr/0003-windows-capture-c-abi-bridge.md).
- M2 live menu trial: 245 frames/5.01 seconds, 48.9 WGC FPS, zero reported errors, verified 1920x1080 PNG. Window metrics do not establish decoded FPS, stream resolution or translation latency.
- M3 region slice: explicit frozen-preview calibration, three region selections, owned cropping and bounded RGB stabilization. Debug/Release CTest 17/17 each; capture-OFF 3/3. Generated-window UI self-tests passed in both builds: 31 observations, 3 stable events. Independent review found no actionable bug. [Verification](m3-verification.md), [ADR 0004](adr/0004-regions-and-change-detection.md).

## Next Task and Limits

Next: user-assisted live M3 calibration/region trial, then separate OCR-provider design. Start with `regions_debug --demo`; drag content, Enter, drag up to three regions, Enter. `C` recalibrates, `R` replaces regions, Backspace removes one, Escape exits. Live mode requires explicit PID and fresh confirmation of game content. Check real subtitle/menu changes, resizing and TV/controller continuity; measure processing/crop costs. OCR, text deduplication, translation and mobile remain unimplemented. Reuse settled research.

Game/machine/network details and screenshot hashes are private in ignored `.env`; never print them. Codec, numeric stream settings, HDR and actual capture GPU remain unknown. Do not repeat account setup or request validated PNGs.

Native capture needs interactive context (sandbox WGC failed `0x80070424`); generated UI tests need no WGC. No hard GPU-call deadline. Thresholds can miss brief/subthreshold text; animation can prevent stabilization. Source session/dimension changes require explicit recalibration.

## Session Rules

Turkish user communication; English engineering files. Explicit Astra/Sol routing was used for M3; child runtime identity was not independently exposed. [Agent/terminal guide](agent-workflow.md).

Build/test: `cmake --preset debug`, `cmake --build --preset debug`, `ctest --preset debug` (also `release`). Demo: `.\build\release\regions_debug.exe --demo`. Activity: `tools/watch-agents.ps1`.

The user authorized the local M3 checkpoint commit. No push, install, live capture or account/upstream change was performed. Captures/logs/private Markdown stay ignored. Never publish PSN identifiers, tokens, registration data or private context.

