# Local Gameplay Video OCR Validation

Status: bounded validation completed; real subtitle limitations found. This is not a game-OCR acceptance pass. The user supplied a local English-subtitled MKV for testing instead of an immediate PS5 trial. No source media, previews, expected text or recognized text is tracked/uploaded.

## Method and Decoder

Media Foundation metadata: 3840x2160 AV1, about 60.00024 FPS, 499.981 seconds, 744,436,799 bytes. Native RGB32 negotiation failed with 0xc00d5212 (codec unavailable). Compressed AV1 samples mistakenly exported by the exploratory MF probe were invalid images and excluded entirely.

The installed LibVLC 3.0.8 decodes the supplied file using a private C17 bridge, dynamically loaded from an explicit local path. No install, download, PATH change or live capture occurred. Output is explicitly rescaled to 1920x1080 RV32. Owned Frame copies enter the unchanged core; source PTS is absent. `acquired_at` is actual monotonic callback delivery time. Requested seeks/player clock are approximate, not verified original-frame PTS. The tool pins the reviewed installed vmem implementation; it is an opt-in diagnostic, not a new production capture source. [VideoLAN callback contract](https://videolan.videolan.me/vlc-3.0/group__libvlc__media__player.html).

Six valid previews were exported locally; five were visually inspected and transcribed before OCR. A single normalized full-render ROI (x=.20, y=.80, width=.60, height=.05; 1152x55 actually mapped pixels; nominal height54) was selected visually and used unchanged. The subtitle backplates occupy only part of this fixed band; the rest includes moving scenery. No threshold, preprocessing, PSM or core stabilization change was made. Existing pinned Tesseract/English model and PSM 6 were reused.

## Selected Still Baseline

Each validated BMP was read with checked header/dimensions/byte count and passed through crop_frame, OcrScheduler grayscale conversion and the real Windows CLI provider. Expected text stays in ignored private reference files; logs show status/byte/match counters only. Five Debug cases and the same five Release cases returned identical results:

| Requested preview seek (seconds; not exact PTS) | Normalized output bytes | Exact expected match | Outcome |
| --- | --- | --- | --- |
| 30 | 0 | No | Empty successful OCR |
| 60 | 50 | No | All 9 expected token occurrences found, but full text differs |
| 120 | 0 | No | Empty successful OCR |
| 240 | 31 | Yes | Exact normalized match |
| 360 | 0 | No | Empty successful OCR |

Thus 1/5 selected samples matched exactly and 3/5 returned empty text despite visible subtitles. All provider calls returned success; API success does not prove recognition quality. ASCII casefolded token occurrence overlap is not word error rate and does not penalize extra words. This small, selected, rescaled sample does not establish a general accuracy percentage. Seek 120's player clock initially reported zero, so the reference belongs to the inspected saved image, not a claimed exact source timestamp.

## Paced Stable-Region Pass

One scheduler/provider was used; the owner continuously processed consumed frames and polled completions asynchronously. No repeated raw submissions cancelled active recognition. Three separate 20-second intervals used the same fixed ROI and unchanged RegionPipeline defaults. External process timeouts bounded each controlled run.

| Requested interval | Callbacks | Sampled / consumed | Maximum sampled gap ms | Stable OCR submissions |
| --- | --- | --- | --- | --- |
| 30-50 s | 1202 | 187 / 186 | 127.523 | 0 |
| 120-140 s | 1202 | 186 / 185 | 125.681 | 0 |
| 240-260 s | 1203 | 185 / 184 | 158.306 | 0 |

All three exited normally, drained work and reported zero callback failures/latest-slot replacements. Total consumed frames: 555. Maximum callback gap across runs: 89.883 ms; sampled gaps remained below the default 500 ms observation-gap reset threshold. No stable batch was admitted, so OCR was never invoked in these passes. This is consistent with moving background preventing full-region RGB stabilization, rather than an engine invocation failure. It is a limitation to investigate, not a reason to relax thresholds silently.

A Release 240-245 s smoke run also exited normally: 303 callbacks, 47 samples consumed, 127.189 ms maximum sampled gap, zero stable submissions/failures. These are local rendered-delivery observations, not deterministic original-frame replay, original frame coverage, decoded throughput, or PS5/network/end-to-end latency.

## Verification and Incident

Coordinator Debug/Release builds passed without reported warnings. CTest passed 29/29 in each; capture-OFF/OCR-ON/video-tool-ON Debug built and passed 9/9. Ordinary CTest does not open user media. Independent read-only Sol review found no remaining blocking issue for the bounded diagnostic modes. Architecture was explicitly Astra; implementation/review Sol, without independent runtime model attestation.

The user reported visible errors from the exploratory `vlc_probe.exe`. Its unchecked null media object after a rejected path caused a native crash. The probe was stopped and its executable retired with a `.disabled` suffix. Corrected code uses native paths, checked exports/objects/allocation, aligned buffers, callback exception containment, restricted DLL search, ordered stop/release and process error mode. Preview-only code was independently reviewed before controlled re-execution with external timeouts and no console window. An initial smem ABI suspicion was withdrawn; it is not a verified cause. Invalid exploratory previews are not test evidence.

## Reproduce and Next Work

Enable `COMPANION_BUILD_VIDEO_VALIDATION=ON` with `COMPANION_BUILD_WINDOWS_OCR=ON`; the new option defaults OFF and is independent of capture. `video_validation --help` documents explicit preview, still baseline and paced modes. Preview/expected-reference files must be local and ignored; file overwrite and format checks apply. Local safe result counters remain in `build/video-validation/`.

Next investigate subtitle recognition preparation/segmentation and a stabilization criterion robust to moving scenery before treating the pipeline as game-ready. Preserve these baseline results for comparison. Source format changes, SDR provenance, WGC acquisition, controller continuity, translation, live PS5 quality and latency remain unverified. No further tuning was performed in this test milestone.

Later [subtitle-quality work](subtitle-quality-results.md) separately implements experimental admission and preparation; preserve this unchanged original baseline for comparison.
