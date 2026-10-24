# M3 Verification - Regions, Cropping and Change Detection

Date: 2026-10-24. Status: generated-frame verification passed; basic live behavior has preliminary user support. The controlled text-transition response was tentative, not a measured acceptance benchmark. This is the region/change-detection portion of M3; OCR and text deduplication are not implemented.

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
| Debug `regions_debug --self-test --run` | PASS, latest: 40 generated observations, 3 stable events |
| Release candidate `regions_debug --self-test --run` | PASS, latest: 40 generated observations, 3 stable events |
| Independent source review | No verified actionable finding |
| Basic live-region update and controlled stable-text transition | Preliminary user-reported success; tentative acknowledgement |
| Repeated recognition accuracy / latency / sustained native performance | NOT MEASURED |

Ordinary CTest opens no UI or capture session. New portable tests cover nonuniform padded-stride crop pixels, metadata/lifetime, calibrated offsets, invalid geometry/settings, transactional edits, three-region/storage limits, stable/unchanged/A-B-A behavior, local RGB changes, noise/alpha/padding, fixed-anchor drift, duplicates/backward time/skipped sequences, long gaps, session/resize/reset and independent regions. Retention tests verify atomic batch retry and the aggregate byte limit across configuration changes. Release checks remain active.

The opt-in UI test sends selection messages only to its own generated-data window. It verifies reverse/outside drags, the three-region cap and Backspace, viewport resize, configuration, stable crop thumbnails, unchanged suppression and geometry/session invalidation. It uses no WGC or PS5 imagery. No screenshot artifact or manual live-selection result is claimed.

Initial integration exposed a wide-cursor resource mismatch and warnings, which were corrected. CLI rejection expectations were aligned with the existing exact-diagnostic harness; a test vector uses checked indexing to remove an optimized-build warning. Both final suites passed after those corrections.

## Live Usability Follow-up

The user repeatedly found the two Enter stages unclear; this was usability evidence, not a verified core/capture failure. A narrowly routed Sol worker added Turkish stage banners and native action buttons, selected-region counts, guarded Enter/button transitions and immediately visible selection thumbnails. Each thumbnail separately distinguishes a frozen selection preview from a stable detector result. The UI now requires at least one region; core empty-configuration support is unchanged.

The extended self-test exercises actual `WM_KEYDOWN`/`WM_COMMAND` paths, disabled actions, repeated Enter with no regions, focused-button Enter/C/R handling and focus restoration after dragging. Debug/Release builds and CTest passed again, 17/17 each, without reported compiler warnings. Both updated UI self-tests passed with 31 generated observations and 3 stable events. A focused independent read-only review reported no verified actionable finding. Capture-OFF was not rerun for this UI-only change; the earlier 3/3 result remains historical.

The updated Release live tool was launched after the user's ongoing game-content confirmation. Its ignored phase-only stdout reported `first_frame_observed`, and an interactive process check confirmed a responding window. This proves that the application accepted a live frame; it does not establish correct content calibration, stable crops, OCR accuracy or performance. Manual selection/event outcomes remain pending. No image was exported or account/game input sent.

Subsequent live diagnostics reached `phase=running selected_regions=2`. Before the latest reconfiguration, the same application instance reported 19 cumulative stable-region events. This verifies live detector event production across those earlier selections; it is neither the latest configuration's event count nor recognition accuracy. Visual crop correctness, timing distributions and renewed TV/controller continuity remain unverified, so the full live gate is still open.

## Live Preview Separation

The user reported moving main video with old bottom-region images. The implementation held last-stable snapshots by design; the UI did not provide continuous region previews. Before restarting, diagnostics reached 29 cumulative stable events, supporting continued live processing rather than a proven acquisition failure.

The UI now presents three live/frozen-selection cards and three independent last-stable cards. Live thumbnails sample directly from checked content-relative source bounds using the frame stride, at most every 100 ms. No full-size crop is allocated for display refresh; six 140x110 BGRA buffers bound retained thumbnail pixels to 369,600 bytes, excluding transient replacements and full-frame/capture storage. Detector timing and output suppression are unchanged.

Debug and Release-candidate builds completed without reported warnings; CTest passed 17/17 in each. Both expanded UI self-tests passed with 40 generated observations and 3 stable events. New deterministic padded-frame checks verify 50 ms throttling and eight alternating frames advancing live pixels/sequence without changing the prior stable snapshot or emitting unstable work. Geometry invalidation clears both card sets. A focused read-only review found no verified actionable bug. The standard Release target was rebuilt from the same source after normally closing the old debug window.

Only the region tool was restarted; chiaki-ng was left running. The new instance reported its first frame and exposed a responding window. No image export, account action, game input or performance claim was made.

The user confirmed live-card updates and initially described static last-stable cards. Diagnostics independently showed three selected regions, increasing observed-frame sequences and 17 cumulative stable events. After instructions to hold stationary menu text, change it and hold again, the user tentatively said it appeared to work. Record preliminary user-reported success for that controlled transition; the agent did not visually inspect the cards, time the response or assess every region. Continuous motion can legitimately prevent stabilization.

## Limits and Next Step

Computer Use initialization failed because its Node runtime path was missing; no automated live UI selection or screenshot inspection was performed. Live evidence combines application diagnostics and the user's observations, with the tentative text-transition result preserved as such. The tool remains open. Earlier M0 TV/controller evidence remains valid for that setup, but this trial did not repeat a timed long-run continuity test.

The 100 ms sampling interval, 250 ms stabilization, 16-level channel delta and 0.1% changed-pixel fraction are heuristics. Full-resolution comparison avoids sparse-grid misses, but subthreshold edits and brief subtitles can still be missed; moving backgrounds can prevent output. Three retained crops block further output until released. UI thumbnails release crop allocations promptly.

Acquisition timestamps remain host-local. The UI shows last processing duration, not end-to-end latency or a sustained performance distribution. No real-game OCR readiness, CPU/memory utilization, accuracy, HDR behavior or mobile portability benchmark was measured. Native capture retains M2's interactive-desktop and synchronous-readback limits.

Next proposed task: a separate OCR-provider and orchestration design by Astra. Carry forward the validated region contracts and tentative live evidence. Later validate real text recognition, brief dialogue and moving backgrounds, and measure processing/crop costs under recorded private conditions. Do not infer recognition quality or translation latency from visual-change events.
