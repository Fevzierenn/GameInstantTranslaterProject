# Session Handoff

Checkpoint: 2026-10-24, M3 `0284e21`, UI clarity `306d1f6`, and live/stable preview separation (see latest Git log). Restarted tool received a frame; new live-card validation remains pending. Replace stale state without transcripts or secrets.

## Accepted Direction

Windows-first Turkish PS5 translation; mobile later. Preserve TV/controller gameplay. Keep chiaki-ng external and core independent of platform/provider APIs. [Architecture](task-1-architecture.md), [ADRs](adr/).

## Completed and Verified

- M0: user-reported 30+ minutes of TV gameplay, controller restart and secondary-account streaming passed; input isolation is not universally guaranteed. [Evidence](m0-status.md).
- M1/M2: portable C++20 core and private C17 WGC bridge. Live menu trial: 245 frames/5.01 seconds, valid 1920x1080 PNG; not decoded FPS or translation latency. [Results](m2-verification.md).
- M3: calibration, three regions, owned crops, bounded stabilization, Turkish steps/buttons and empty-selection guards. Separate live/last-stable cards now fix stale-preview confusion. Debug/Release-candidate CTest 17/17 each; UI tests 40 observations/3 events. Standard Release rebuilt. Capture-OFF previously 3/3, not rerun for UI-only changes. Reviews found no actionable bug. [Verification](m3-verification.md).

## Next Task and Limits

The user reported moving video but stale ROI cards; those held last-stable snapshots, not live views. Old instance produced 29 cumulative stable events. It was normally closed and the updated tool opened against the confirmed game, receiving its first frame. Reselect content/regions, then verify **Canlı** updates while **Son kararlı** may stay old. New live-card correctness and TV/controller continuity remain unverified. Computer Use runtime is missing; use safe ignored `logs/m3-live-ui-*.log` diagnostics, including bounded sequence-progress events. Check processes before relaunching.

Flow: drag game content, click **Oyun alanını onayla**; draw 1-3 subtitle rectangles, click **Seçilen bölgelerle başlat**. `C` recalibrates, `R` replaces regions, Escape exits. Verify live crops/events and TV gameplay before closing the gate. OCR, text deduplication, translation and mobile remain unimplemented.

Game/machine details are private in ignored `.env`; never print them. Codec, numeric stream settings, HDR and actual GPU remain unknown. Do not repeat account setup or request validated PNGs.

Capture needs interactive context; no hard GPU-call deadline. Thresholds can miss brief text; animation can prevent stabilization. Source session/dimension changes require recalibration.

## Session Rules

Turkish communication; English engineering files. M3 used explicit Astra/Sol routing; runtime identities were not independently exposed. [Agent guide](agent-workflow.md).

Build/test: `cmake --preset debug`, `cmake --build --preset debug`, `ctest --preset debug` (also `release`). Demo: `.\build\release\regions_debug.exe --demo`. Activity: `tools/watch-agents.ps1`.

No push, install, input injection, image export or account/upstream change. Keep captures/logs/private context ignored. Leave the tool open; do not mark live validation passed without results.

