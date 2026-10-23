# Session Handoff

Checkpoint: 2026-10-24, M2 complete; user requested a session handoff and local commits after privacy review. Code checkpoint: `3bef5fc`; use `git log --oneline` for the documentation checkpoint. No development is running. Read this first; open deeper references only as needed. Replace stale state, without transcripts or secrets.

## Accepted Direction

Windows-first PS5 translation into Turkish; Android/iOS later. Keep the player on TV. Use external unmodified chiaki-ng and replaceable providers. Core stays free of Windows/Qt/FFmpeg APIs. [Architecture](task-1-architecture.md), [ADRs](adr/).

## Completed and Verified

- M0: user confirmed 30+ minutes, controller off/on and normal primary-account TV gameplay during secondary-account Remote Play. PC input stays enabled for the secondary account without observed main-game interference; not a universal isolation guarantee. [Evidence](m0-status.md).
- M1: C++20 core, immutable frames, bounded mock, lifecycle, regions, CLI, tests and agent roles. Source-copy/session P2 fixed and closed.
- M2: private C17 WGC bridge and C++20 source/CLI; no installs. Debug/Release CTest 10/10 each, capture-OFF 2/2, synthetic native tests passed. Independent review found no actionable source bug. [Results](m2-verification.md), [ADR 0003](adr/0003-windows-capture-c-abi-bridge.md).
- User-confirmed live trial: 245 frames/5.01182 seconds, 48.8845 observed WGC FPS, zero reported errors; verified `captures/m2-live-01.png`, 1920x1080. Menu view, not sustained gameplay. Window size/FPS do not establish stream resolution/decoded FPS or translation latency.

## Next Task and Limits

Next proposed scope: M3 video-content calibration, up to three selectable regions, cropping and change detection; OCR/provider decisions separately. Only normalized region metadata/mapping exists: no selection UI, pixel cropping, change detector, OCR, translation or mobile code. On resume, inspect `include/companion/regions.hpp` and `include/companion/windows/window_capture_source.hpp`, then ask Astra for the narrow M3 design before Sol implementation. Reuse established toolchain/chiaki research.

Tested setup: a PS5 game and wireless PS5 controller; game title, local network/hardware details and screenshot hashes are retained only in ignored `.env`. Codec, numeric stream settings, HDR and actual capture GPU remain unrecorded. Do not repeat account setup or request the already-validated PNGs.

Native capture needs interactive user context: sandbox `CreateForWindow` returned `0x80070424`, identical tests passed outside it. Capture only the intended game window; keep PNGs private/ignored. No hard deadline on GPU map/close.

## Session Rules

Turkish user communication; English code/comments/docs. Announce routing: Astra `gpt-6-astra` for significant design, explicit Sol `gpt-6.1-sol` for implementation. Parent configuration is not runtime attestation. [Agent/terminal guide](agent-workflow.md).

Build/test: `cmake --preset debug`, `cmake --build --preset debug`, `ctest --preset debug` (also `release`). Activity: `powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\tools\watch-agents.ps1`.

M2 is complete; M3 awaits the next session's instruction. The user authorized local checkpoint commits after privacy review; use `git log --oneline` for exact commit IDs. No push, installation or account/upstream change is authorized. `.env`, captures, logs and private Markdown are ignored. Public docs are sanitized; never log or publish private local context, PSN identifiers, tokens or registration data.

