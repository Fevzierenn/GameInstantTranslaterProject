# Session Handoff

Checkpoint: 2026-10-24, M3 `0284e21` plus verified UI-clarity changes; see latest Git log. Updated live tool received a frame; region/event validation remains pending. Replace stale state without transcripts or secrets.

## Accepted Direction

Windows-first Turkish PS5 translation; mobile later. Preserve TV/controller gameplay. Keep chiaki-ng external and core independent of platform/provider APIs. [Architecture](task-1-architecture.md), [ADRs](adr/).

## Completed and Verified

- M0: user-reported 30+ minutes of TV gameplay, controller restart and secondary-account streaming passed; input isolation is not universally guaranteed. [Evidence](m0-status.md).
- M1/M2: portable C++20 core and private C17 WGC bridge. Live menu trial: 245 frames/5.01 seconds, valid 1920x1080 PNG; not decoded FPS or translation latency. [Results](m2-verification.md).
- M3 region slice and UX fix: calibration, three regions, owned crops, bounded stabilization, Turkish steps/buttons, immediate labelled previews and empty-selection guards. Updated Debug/Release CTest 17/17 each; UI tests 31 observations/3 events. Capture-OFF previously 3/3, not rerun for UI-only changes. Independent reviews found no actionable bug. [Verification](m3-verification.md), [ADR 0004](adr/0004-regions-and-change-detection.md).

## Next Task and Limits

Updated UI is open for the confirmed live game. First frame and a responding window were verified. Phase diagnostics reached `regions` with zero selected regions: content was confirmed, subtitle selection still pending. Computer Use cannot initialize (Node runtime path missing); use phase-only ignored `logs/m3-live-ui-*.log`, not screenshots/private data. Check processes before relaunching.

Flow: drag game content, click **Oyun alanını onayla**; draw 1-3 subtitle rectangles, click **Seçilen bölgelerle başlat**. `C` recalibrates, `R` replaces regions, Escape exits. Verify live crops/events and TV gameplay before closing the gate. OCR, text deduplication, translation and mobile remain unimplemented.

Game/machine details are private in ignored `.env`; never print them. Codec, numeric stream settings, HDR and actual GPU remain unknown. Do not repeat account setup or request validated PNGs.

Capture needs interactive context; no hard GPU-call deadline. Thresholds can miss brief text; animation can prevent stabilization. Source session/dimension changes require recalibration.

## Session Rules

Turkish communication; English engineering files. M3 used explicit Astra/Sol routing; runtime identities were not independently exposed. [Agent guide](agent-workflow.md).

Build/test: `cmake --preset debug`, `cmake --build --preset debug`, `ctest --preset debug` (also `release`). Demo: `.\build\release\regions_debug.exe --demo`. Activity: `tools/watch-agents.ps1`.

No push, install, input injection, image export or account/upstream change. Keep captures/logs/private context ignored. Leave the tool open; do not mark live validation passed without results.

