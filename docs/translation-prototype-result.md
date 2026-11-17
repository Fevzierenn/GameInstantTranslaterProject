# Offline Translation Review Prototype Result

Checkpoint: 2026-11-13. The user authorized using the newly supplied local GTA video and implementing the discussed prototype autonomously. A separate native exporter and local Tk review application are implemented. The deliverable covers prepared examples, not arbitrary automatic translation or live PS5 translation.

Acceptance correction: the user subsequently reported that the delivered prototype looked unhealthy. The original test passes below did not establish usable preview size, resize behavior or a coherent initial flow. The sample viewer was repaired under [the follow-up decision and results](translation-prototype-repair.md); this report is historical implementation evidence, not acceptance of the intended game translator.

## Delivered behavior

`video_review_export` reuses the existing private C17 libVLC bridge, C++20 frame/region contracts, OCR scheduler and Windows Tesseract provider. It exports explicitly requested observations, private PPM images and a versioned JSON manifest with media/image hashes, requested and approximate player positions, pixel ROI, original OCR/status/profile and OCR timing. Output requires a new session directly under ignored `build/translation-prototype/`. Partial checkpoints survive failures; complete manifests are published atomically. Existing sessions are not overwritten.

`tools/translation_review.py` displays the frame, enlarged subtitle region, immutable raw OCR, editable English and read-only Turkish. Assistant-reviewed source can seed the editor with visible provenance, while initial confirmation remains false. Explicit confirmation selects only a prepared translation bound to the exact source, media, observation, image, scene, source provenance and confirmed context. Edits, navigation and scene resets invalidate confirmation and Turkish. An unmatched revision remains unavailable. Requests and authored bundles can be exported/imported locally; there is no network or translation-provider call.

See [usage](translation-prototype-usage.md) and [Astra design](translation-prototype-design.md). New optional native targets remain behind the existing video/OCR build switches; portable core, live region UI and historical recognition candidates were not changed.

## Supplied-video development demonstration

The source is the newly supplied 220,915,330-byte MKV in ignored `build/test-media/`. Three preview-only seeks at 30, 45 and 60 seconds established the visible subtitle position; those previews invoked no OCR. Before the actual export, six requested seeks were selected at 35, 40, 45, 50, 55 and 60 seconds. Render size is 1920x1080; fixed pixel ROI is `(230, 993, 1460, 77)`. The unchanged baseline preparation and Tesseract PSM 6 were used once per observation. No recognition tuning, beam retry, new model, dependency installation, media upload or sealed-reserve access occurred.

All six OCR calls returned success; that is transport/status evidence only. The coordinator visually inspected each saved subtitle strip and separately authored its source transcription. This exposed, selected inspection is development evidence, not independent accuracy validation:

| Observation | Requested seek (s) | Visible subtitle | Raw OCR equals visual transcription | OCR elapsed (ms) |
| --- | ---: | --- | --- | ---: |
| sample_001 | 35 | No | No: nonempty false positive | 728 |
| sample_002 | 40 | Yes | No | 226 |
| sample_003 | 45 | Yes | Yes | 185 |
| sample_004 | 50 | Yes | No | 171 |
| sample_005 | 55 | Yes | No | 174 |
| sample_006 | 60 | Yes | Yes | 153 |

Thus three visible sources needed correction, two were already exact, and one blank observation needed an explicitly empty reviewed source. Raw OCR is retained in every case. The blank source cannot be confirmed or translated. None of these corrections is counted as OCR success.

Five real Turkish translations were authored by the assistant from the reviewed sources. Their provenance states that they are prepared examples without an automatic provider or independent bilingual quality validation. The private bundle contains 31 exact bindings for different subsets of the earlier confirmed observations in the initial scene; those are five unique authored translations, not 31 translated utterances or dynamic context inference. No speaker labels or missing dialogue were invented. Changing a reviewed source or scene can make the prepared lookup unavailable.

The export process completed with exit zero and empty stderr in 7.7084328 seconds under an external 180-second watchdog. Per-observation OCR times above are offline scheduler/provider wall times, not PS5-to-Turkish or natural subtitle latency. Requested positions and player clock are approximate; original source PTS is absent. Sparse observations do not establish coverage or recall for the 16-minute video.

## JSON serialization incident and evidence preservation

The first successful media run exposed a JSON writer bug: argument-dependent overload resolution selected `std::quoted` for some `std::string` values, leaving literal control characters inside JSON strings. The malformed original manifest was preserved. The coordinator parsed it with control-character tolerance and reserialized the identical decoded values as valid JSON; all six native image hashes were independently verified. No frame extraction or OCR was repeated, and no observation text was repaired during serialization.

The native helper was renamed to an unambiguous `json_string` and covered by four synthetic assertions for quotes, backslashes, line endings, tabs, NUL/control bytes and UTF-8. Final Debug/Release binaries were rebuilt and tested. The initial media-run executable had already been overwritten when this incident was identified, so its exact executable hash is unavailable; do not present this demonstration as a frozen-binary comparison. Final executable SHA-256: `481f2c9bb9636c3f5991c41abb60556e5412516a7ff53f4d32aaa09f25439950`.

- Original malformed manifest SHA-256: `b517b606aa4704f563843dddf0da607f9c2a56725355d62b3e9268874fbed224`.
- Reserialized valid manifest SHA-256: `9df5de46f552b659bd6db3d28ab88cd2be922a9ed3ef653f5c953135ff3aa5ee`.
- Prepared translation bundle SHA-256: `940c45ddb9619a0ba822fe7276f3f107a29f773c6f4a621b01a92270354f215f`.

Private artifacts live under `build/translation-prototype/gta-arguing-20261113/`; the source, frames, raw/edited text and translations remain untracked. The local `open-review.cmd` opens the prepared session without an install. The preparation helper exports only hypothetical future lookup bindings, never resumed user-confirmation state.

## Verification and limits

Sol implementation reports full Debug and Release builds plus **65/65 CTest each**. A capture-OFF/OCR-ON/video-ON build passed and its 14 focused checks passed. Independent Sol review reproduced **14/14 focused native/CLI/panel CTest checks per Debug/Release** and **23/23 synthetic panel tests**, with no remaining scoped blocker. Ordinary CTest never opens user media or captures the desktop.

The additional explicit `tests/translation_review_tk_smoke.py --run` passed **27 assertions**, independently reproduced by the reviewer. It renders the real panel with generated images and invented dialogue, invokes its own Tk buttons and edit callbacks, and checks exact prepared Turkish, invalidation, unmatched-source unavailability, blank-source rejection, distinct raw OCR, enlarged ROI, navigation and fail-closed shutdown after synthetic image mutation. It opens/closes only its own windows, traps callback exceptions and has a 30-second outer process timeout; it uses no OS desktop automation, screenshot capture, user media or provider. It caught an initial small-screen clipping defect; adaptive geometry now fits the observed 1536x864 screen with an 1180x784 client and all action/footer controls mapped inside it. This is current-screen layout evidence, not exhaustive DPI/resize testing or a screenshot review.

The real manifest, images and prepared sidecar passed bounded importer validation. Headless checks using the real prepared bundle reproduced matching lookup, edit invalidation, unmatched-source unavailability and an initially unconfirmed session. These are state simulations, not actual user confirmations or translation inference.

The panel was launched in the interactive user session and its expected Python window title appeared in the desktop inventory. Desktop screenshot/accessibility capture did not expose the intended Tk contents reliably; no blind input was sent and no visual click-through pass is claimed from those captures. An initial forced-process-restart proposal was rejected by automatic review; a safer launch without terminating existing processes succeeded. Existing panel processes were left intact. That visible window loaded before the final responsive-layout change; reopening the local shortcut loads the current code.

Architecture routing was `gpt-6-astra`; implementation and independent review were `gpt-6.1-sol`. The architect reported an explicit model identity in its runtime developer message; configuration and agent reports are not independent infrastructure attestation. Selected public summaries were written through `tools/write-agent-event.ps1`, with no dialogue or secrets.

The existing in-process libVLC setup/stop cannot be interrupted by the application's polling deadlines; use an external process watchdog for bounded media jobs. No general OCR gate was closed, no historical candidate was promoted, and no new live PS5/controller, automatic-provider, Turkish-quality or complete-video event-recall milestone was passed. No commit or push was performed for this increment.
