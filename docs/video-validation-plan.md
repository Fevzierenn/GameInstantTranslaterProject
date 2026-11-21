# Offline Game Video Validation

Status: scoped design, 2026-10-28. Architecture routed to `gpt-6-astra`; repository role configuration confirms that selection, not runtime identity attestation. Implementation belongs to the explicitly routed Sol worker. No installation or PS5 capture is part of this task.

## Evidence and Scope

- [Coordinator-reported] The user supplied an MKV game recording under ignored `build/test-media/` and authorized local testing. FFmpeg, ffprobe and VLC were not found on PATH; later inventory found VLC installed outside PATH, no checked Python codec packages, and local MinGW Media Foundation headers. The worker is probing Media Foundation first; headers alone do not prove decode support.
- [Verified repository] `Frame::copy` owns BGRA8 pixels; `RegionPipeline` uses `acquired_at` for temporal gates and source sequence for order. Defaults sample at 100 ms, require 250 ms stability and three observations, and reset candidates after gaps above 500 ms. Continuous background motion can prevent all emissions.
- [Verified repository] `OcrScheduler` consumes owned region crops, creates bounded grayscale storage and invokes the existing Windows Tesseract provider. The pinned local engine/model already passed generated fixtures. Do not redo engine supply or account setup.
- [Unverified] This video's codec, decoder compatibility, dimensions, timing, subtitle placement and recognition quality. Inspect representative decoded frames before selecting a region or transcribing ground truth.
- [Worker-reported probe] Media Foundation read metadata as 3840x2160 AV1, approximately 60 FPS and 499.981 seconds, but RGB32 negotiation failed with `0xc00d5212`; decoding has not been demonstrated by that path. Installed VLC is the next capability candidate. Validate its output before treating metadata as decoded evidence.

## Smallest Integration

Use an opt-in diagnostic runner with an offline decoder or a bounded frame manifest reader. Feed actual decoded images into the existing `Frame`, `RegionPipeline`, `OcrScheduler` and `TesseractCliProvider`; do not change their production behavior. Do not implement a product video source or change `IFrameSource::take_latest()` to mean sequential delivery.

Probe native Media Foundation support for this exact file first with the available headers/runtime. MKV/container support alone does not establish codec support. If it fails, consider the already installed VLC only after proving that the selected integration preserves presentation timestamps with decoded pixels; periodic snapshots alone are insufficient. Keep any external executable/runtime explicit and record its version and conversion settings. Failure is a concrete decoder prerequisite, not permission to install a replacement.

A native decoder belongs entirely inside the Windows diagnostic target. Follow the private C17 bridge convention where native headers/toolchain require it; expose only plain buffers, dimensions, stride, timestamps, status and opaque ownership. Core receives no COM, Media Foundation, Python or FFmpeg types. The decoder owner is noncopyable/nonmovable. Release decoder samples only after copying; a retained `FramePtr` must survive decoder shutdown. Normalize to top-left BGRA8 SDR, validating stride, dimensions and checked byte counts; reject unsupported color/format changes rather than silently relabeling them.

Decode sequentially in presentation order. Preserve media PTS/time base in `source_timestamp`. For this diagnostic only, set `acquired_at = fixed_virtual_origin + (PTS - first_PTS)` so decoding speed and OCR waits cannot alter stabilization. Record this explicit virtual-time override; it is not a host acquisition timestamp or latency measurement. Provider deadlines and process timings still use the real steady clock. Require increasing sequence numbers, validate PTS order, and fail/report discontinuities or missing timing; do not manufacture constant FPS for an unverified variable-rate file. Use a fresh session per replay; stop on dimension change pending explicit recalibration.

Process frames incrementally; avoid exporting an entire decoded video or retaining an unbounded list. Keep only the current decoded frame and existing bounded pipeline/scheduler storage. Release all returned crop aliases before the next `process()` call. A short declared interval is sufficient for initial validation; record every deliberate temporal subsampling policy. Prefer every decoded frame for the stable pass so existing 100 ms gating selects observations itself.

If the available VLC interface exposes a player clock rather than frame PTS, do not put that clock into `source_timestamp` or claim deterministic presentation replay. Raw decoded-image OCR remains possible with explicitly approximate playback labels. A separate paced decoded-delivery experiment may use actual monotonic callback acquisition time and record callback sequence, gaps and drops; leave source PTS absent. Such a run measures the delivered sequence, not original-frame coverage, and must service OCR asynchronously rather than pause a running player to drain it. Clearly distinguish this weaker evidence mode from the deterministic two-pass protocol below.

## Two Comparable Passes

1. Inspect a few representative local sample frames, select one explicit subtitle ROI relative to an explicit content rectangle, then freeze the selection for both passes. Include subtitle-visible and blank moments. Store samples, raw text and detailed reports only under ignored local build output.
2. Transcribe a small human-readable subset with exact media timestamps before examining OCR output. Record uncertain/occluded text as excluded rather than guessing. Record ROI coordinates, interval, engine/model, PSM and all detector settings.
3. **Raw-crop baseline:** at the selected ground-truth timestamps, use `crop_frame` and submit the crop through a separate scheduler configured for that run, bypassing only stabilization. Use the same engine, grayscale path and PSM as the stable pass. Drain each job before advancing; record success/empty/error and normalized exact-text agreement for this subset.
4. **Unchanged stable pipeline:** replay the interval in presentation order through `RegionPipeline`, submit only its actual emitted batches, and drain submitted OCR work before continuing. Record input count, stable emission count/PTS, accepted OCR results and subtitle intervals with no stable emission. Do not add a forced timer, mask, threshold tuning or alternate OCR trigger to make the result pass.

Draining jobs makes this a deterministic recognition/stabilization experiment, not a real-time queue-load test. Zero stable emissions alongside useful baseline OCR identifies gating starvation on the tested interval; it does not establish general engine accuracy or prove a particular background pixel was responsible. Describe moving-background causation as an inspected explanation unless separately measured.

## Acceptance and Decision

The run is useful whether recognition succeeds or fails: demonstrate real decoded pixels, valid presentation timing, a fixed inspected ROI, reproducible commands/settings, per-sample baseline outcomes and actual pipeline emissions. Keep errors and blank recognition distinct. Report exact matches as numerator/denominator on the manually transcribed subset, never broad game accuracy. Report offline processing time separately; no PS5 capture FPS, controller continuity or end-to-end latency claim follows.

No new production ADR is needed for this diagnostic harness. If evidence shows stabilization starvation, propose a separate ADR amendment with explicit bounded trigger alternatives and their stale-result/CPU tradeoffs before changing the production gate. Existing TV/controller feasibility requirements remain blocking for future live integration and are neither invalidated nor newly verified by file replay.

## Interactive replay in the viewer

Build `regions_debug` with `COMPANION_BUILD_VIDEO_VALIDATION=ON` to enable `--replay <absolute video>` and `--replay-vlc <absolute libvlc.dll>`. Set `--replay-start` to the start in seconds and `--replay-seconds` to a length from 1 to 60. The viewer holds the first delivered frame and closes the preview decoder. Draw one area, then use **Okumayı başlat** to start playback at the requested offset. Use **Alanı değiştir** to hold the preview and reselect during playback. The existing OCR and translation flags apply. Playback is silent and the selected clip ends without looping.

The replay adapter copies decoder callbacks into one latest-frame slot. Acquisition time is the Windows host steady clock at the decoder callback. Sequence counts sampled callbacks and can have gaps when the viewer consumes a newer frame. The viewer timing scope distinguishes saved video from generated and game capture sources. An annotated report must account for source visibility and dropped delivery before claiming coverage or timing acceptance.

For an explicit unattended smoke test, add `--replay-check <x,y,width,height>` in 1080p pixels and `--measure-translation` with the usual OCR and translation provider flags. The check waits for OCR readiness, starts playback with automatic translation in the supplied area, and closes at the end. It requires at least one successful Turkish control write. Use repository-provided media and explicitly selected providers for this check.

When reproducing the launcher’s selected-region flow by invoking `regions_debug` directly, include `--ocr-subtitle-mode` with the selected OCR provider flags. This selects the launcher’s latest-candidate admission policy; its name does not narrow the OCR pixels or classify the text in the selected area. The native viewer’s default stable admission produced no OCR polls on the 22-second comparison clip. Check the printed admission mode before comparing runs.

```powershell
# Supply absolute paths for the media, VLC DLL, and frozen OCR worker inputs.
.\build\release\regions_debug.exe --replay $video --replay-vlc $vlc `
    --replay-start 25 --replay-seconds 22 --replay-check '28,980,1864,96' `
    --measure-translation --deepl-simulated --ocr-subtitle-mode `
    --ocr-local-python $python --ocr-local-bootstrap $bootstrap --ocr-local-config $config
```

### First annotated replay pilot

The pilot covers the GTA clip from 25.000 through 35.000 s in 250 ms steps. OpenCV decoded consecutive frames and verified the 60 fps presentation index before each selected sample. The reference region is `28,980,1864,96` in 1920×1080 coordinates. Visual review of the 41 sampled strips found three readable lines across 17 samples and no readable text in the remaining 24 samples. Appearance and disappearance lie within adjacent sample bounds. The first item was already visible at 25.000 s. Shorter changes between samples and unreadable text remain unscored.

The frozen native engine was checked on one visible sample per item and three visually empty samples. Baseline matched five of six references. The existing sensitive profile matched all six, including the baseline mismatch. In the combined run the sensitive profile matched all 19 scored references across 24 samples, with five previously partial references unscored and zero engine errors. This preserves the previous fixture expectations within this corpus. The sensitive profile also passed a 22-second paced run with the simulated provider, from 25.000 s in the same region. It produced five control writes, including one cached write, and one short-text skip, with no trace drops or discarded completions.

Two exact short reads are 8 bytes each and fall below the current 12-byte automatic translation floor. The maximum sampled visible duration for the three items is 2.00 s within the pilot. A hypothetical publication at the earliest possible onset plus the shortest previously observed uncached host-to-control delay of 2.23 s would be late for all three. That scenario uses separate source and runtime evidence. The logs have no verified common clock for ground-truth visibility and individual control writes, so the actual late and missed counts remain unscored.

The earlier local translation archive contains at least one exact English match for each of the three visible lines. A manual review found that their recorded Turkish outputs preserve the meaning in this scene. This review covers three saved pairs independently of the current paced OCR path. Local reference images, raw ground truth and run traces are in ignored `build/replay-p4-reference-20261121/`.

### Second clip check

An independent visual check of 11 RDR2 sample frames from 12–32 s used 1080p area-downscaled crops from the 4K source. The original selection included a clipped watermark. The game title was visible at 20 and 22 s. The 460×46 title-only selection excluded the watermark geometrically: its two blank frames read empty, and both variants returned empty on both visible title frames. The replay smoke test only verifies control writes, so a passing replay does not resolve this miss.

Adding 20 zero-valued rows above the same 460×46 pixels yielded 4/4 exact in each variant, including both blanks. The synthetic rows matched the natural black area above the crop byte for byte in these four frames. A separate six-case check at height 66 and widths 460, 920 and 1864 also matched all references in the candidate. This identifies a narrow-region geometry sensitivity with an offline mitigation. Live behavior and fidelity on other narrow regions still need evaluation before adopting a padding transform, with coordinates mapped back to the original selected region.

The paced check used the original `28,980,1864,96` selection and scripted translation on both variants, reversing run order on repeat. Both serial runs failed the delivery check; the candidate passed both. Of twelve serial OCR polls, eleven expired and one nonempty, unscored result was too short for automatic translation. Both candidate runs yielded eight nonempty polls with no OCR errors, producing one and two writes. No trace drops occurred. This comparison leaves both overall source coverage and real provider behavior open.
