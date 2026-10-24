# M3 Verification - Regions, Cropping and Change Detection

Date: 2026-10-24. Status: implemented and validated with generated frames; user-assisted live trial started, results pending. This is the region/change-detection portion of M3; OCR and text deduplication are not implemented.

## Scope and Architecture

Astra was explicitly requested as `gpt-6-astra` for [ADR 0004](adr/0004-regions-and-change-detection.md) and the [implementation specification](m3-plan.md). Two disjoint workers were explicitly routed to `gpt-6.1-sol` for portable processing and Win32 UI; a separate `gpt-6.1-sol` high-effort agent performed read-only review. None of these child contexts independently exposed runtime model identity. Requested routing is not runtime attestation. The coordinator integrated CMake, ran verification and updated documentation.

No installation, chiaki modification, account/input change, OCR/provider work or push was performed. The user subsequently authorized local checkpoint `0284e21` and confirmed current game content for the live trial. Private local context and captured media remain ignored.

## Implemented

- Portable `RegionPipeline`: explicit video-content calibration and up to three content-relative regions; source-session/dimension binding and checked configuration generations.
- Subtraction-safe, stride-aware owned BGRA crops preserving source identity/timestamps; transactional configuration validation.
- Full-pixel RGB candidate and emitted anchors, adjustable noise/fraction thresholds, sample cadence, stabilization and long-gap restart. Stale sequence/backward-time input cannot manufacture observations.
- Atomic output batches and weak allocation tracking: at most three retained crops and aggregate 40 MiB, including across reset/reconfiguration. Configurations also bound signature storage; transient buffers are additional.
- `regions_debug`: native Win32/GDI frozen-preview drag selection, bounded thumbnails, explicit chiaki target verification, generated demo, numeric capture errors and callback-safe cleanup. No persistence or automatic image export.

## Verified Results

Existing MinGW GCC 16.1.0, CMake 4.4.1 and Ninja 1.13.2 were used. Final builds completed without reported compiler warnings.

| Check | Result |
| --- | --- |
| Debug configure/build/CTest | PASS, 17/17 |
| Release configure/build/CTest | PASS, 17/17 |
| Capture-OFF configure/build/CTest | PASS, 3/3; C++ core only |
| Debug `regions_debug --self-test --run` | PASS, 31 generated observations, 3 stable events |
| Release `regions_debug --self-test --run` | PASS, 31 generated observations, 3 stable events |
| Independent source review | No verified actionable finding |
| Live-game region selection/accuracy/performance | IN PROGRESS; tool launched, manual outcomes pending |

Ordinary CTest opens no UI or capture session. New portable tests cover nonuniform padded-stride crop pixels, metadata/lifetime, calibrated offsets, invalid geometry/settings, transactional edits, three-region/storage limits, stable/unchanged/A-B-A behavior, local RGB changes, noise/alpha/padding, fixed-anchor drift, duplicates/backward time/skipped sequences, long gaps, session/resize/reset and independent regions. Retention tests verify atomic batch retry and the aggregate byte limit across configuration changes. Release checks remain active.

The opt-in UI test sends selection messages only to its own generated-data window. It verifies reverse/outside drags, the three-region cap and Backspace, viewport resize, configuration, stable crop thumbnails, unchanged suppression and geometry/session invalidation. It uses no WGC or PS5 imagery. No screenshot artifact or manual live-selection result is claimed.

Initial integration exposed a wide-cursor resource mismatch and warnings, which were corrected. CLI rejection expectations were aligned with the existing exact-diagnostic harness; a test vector uses checked indexing to remove an optimized-build warning. Both final suites passed after those corrections.

## Live Usability Follow-up

The user repeatedly found the two Enter stages unclear; this was usability evidence, not a verified core/capture failure. A narrowly routed Sol worker added Turkish stage banners and native action buttons, selected-region counts, guarded Enter/button transitions and immediately visible selection thumbnails. Each thumbnail separately distinguishes a frozen selection preview from a stable detector result. The UI now requires at least one region; core empty-configuration support is unchanged.

The extended self-test exercises actual `WM_KEYDOWN`/`WM_COMMAND` paths, disabled actions, repeated Enter with no regions, focused-button Enter/C/R handling and focus restoration after dragging. Debug/Release builds and CTest passed again, 17/17 each, without reported compiler warnings. Both updated UI self-tests passed with 31 generated observations and 3 stable events. A focused independent read-only review reported no verified actionable finding. Capture-OFF was not rerun for this UI-only change; the earlier 3/3 result remains historical.

The updated Release live tool was launched after the user's ongoing game-content confirmation. Its ignored phase-only stdout reported `first_frame_observed`, and an interactive process check confirmed a responding window. This proves that the application accepted a live frame; it does not establish correct content calibration, stable crops, OCR accuracy or performance. Manual selection/event outcomes remain pending. No image was exported or account/game input sent.

## Limits and Next Step

After explicit confirmation of current game content, the coordinator launched Release `regions_debug` with the unique current chiaki PID. Read-only process checks in the interactive context confirmed a responding window. This does not verify delivered pixels, selected regions or stable events. Computer Use initialization failed because its Node runtime path was missing; no automated UI selection or screenshot was performed. The user was given drag/Enter instructions, and the tool remains open for their trial. No live result is yet marked PASS.

The 100 ms sampling interval, 250 ms stabilization, 16-level channel delta and 0.1% changed-pixel fraction are heuristics. Full-resolution comparison avoids sparse-grid misses, but subthreshold edits and brief subtitles can still be missed; moving backgrounds can prevent output. Three retained crops block further output until released. UI thumbnails release crop allocations promptly.

Acquisition timestamps remain host-local. The UI shows last processing duration, not end-to-end latency or a sustained performance distribution. No real-game OCR readiness, CPU/memory utilization, accuracy, HDR behavior or mobile portability benchmark was measured. Native capture retains M2's interactive-desktop and synchronous-readback limits.

Next: user-assisted M3 validation on the confirmed game window. Calibrate out chrome/letterboxing, select actual subtitle/menu regions, check unchanged suppression and transitions, resize/recalibrate, and recheck normal TV/controller play. Measure processing/crop costs under recorded private benchmark conditions. Then make a separate OCR-provider design decision; do not infer recognition quality from visual-change tests.
