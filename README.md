# Game Translation Companion

Windows-first validation of context-aware Turkish game translation using chiaki-ng as the intended PS5 Remote Play engine. The player continues using the television; translated content will eventually appear on a separate screen.

Start a new engineering session with [the short handoff](docs/current-state.md).

Current application: **portable core/mock, Windows capture, region selection, local OCR, and experimental English-to-Turkish providers after explicit source confirmation**. The review panel preserves raw OCR, supports editable English, and can follow bounded continuous supplied-video observations. DeepL runs on the free endpoint through a persistent warm worker (~250 ms); a Phase-1 live demo auto-translates a supplied video segment, and the current bottleneck is OCR source quality (bright game backgrounds), not translation. Prepared examples remain a separate mode. This is not unattended or live PS5 translation. See [usage](docs/translation-prototype-usage.md), [current DeepL contract/verification](docs/deepl-provider.md) and [live demo + OCR diagnosis](docs/live-demo-ocr-diagnosis.md).

Gemini is explicitly disabled by user request due latency; its local dispatch and HTTP gates reject new requests. The user rejected Argos Turkish quality. Gemini produced three actual outputs in 974–1,282 ms before a service error stopped the comparison; the local Qwen branch returned no output on its first request. Neither is quality-promoted. General OCR fidelity, Turkish meaning, full comparison, complete subtitle recall and live latency remain open. See [the next acceptance step](docs/next-translation-step.md).

M2's historical short chiaki-ng trial delivered 245 frames in 5.01 seconds with a verified 1920x1080 PNG; window FPS/dimensions are not decoded stream FPS/resolution. M0 functional feasibility passed for that TV/controller setup. These are historical foundation results, not current end-to-end translation evidence. See [M0 evidence](docs/m0-status.md), [M2 verification](docs/m2-verification.md) and [M3 verification](docs/m3-verification.md). General source accuracy, automatic translation quality, live latency and mobile delivery remain unverified.

## Build and Run

Prerequisites: CMake 3.25+, Ninja and a C++20 compiler on PATH. Windows capture additionally uses a C17 compiler and WinRT/D3D/WIC headers/import libraries. The verified environment is standalone MinGW GCC 16.1.0, CMake 4.4.1 and Ninja 1.13.2; no packages are downloaded by this project. Ensure compiler runtime DLLs are on PATH. Python 3.11+ is optional for agent configuration checks; Windows PowerShell 5.1+ is optional for activity watching.

```powershell
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
.\build\debug\debug_cli.exe
```

The `release` preset provides the same commands. On the verified Windows capture build CTest runs 17 desktop-independent tests, including portable region behavior and CLI safety checks. No coverage threshold is defined. Capture defaults on for Windows and can be excluded:

```powershell
cmake -S . -B build/core-only -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCOMPANION_BUILD_WINDOWS_CAPTURE=OFF
cmake --build build/core-only
ctest --test-dir build/core-only --output-on-failure
```

This core/mock/region build has three CTest entries and needs no WinRT/D3D capture bridge.

Expected output in a fresh CLI process:

```text
Mock session=1 sequence=2 size=2x2 stride=12 replacements=1
Mock error: simulated disconnect
Mock restarted session=2; stopped cleanly
```

These are mock frames, not streaming performance. Native WGC readback has separately passed the opt-in generated-window test. The project does not build chiaki-ng itself. MSVC, other operating systems and sanitizers have not been validated.

## Windows Capture Spike

Use only after chiaki-ng displays the intended game. From the repository root:

```powershell
Get-Process -Name chiaki | Select-Object Id, ProcessName
.\build\debug\capture_cli.exe --pid 12345 --seconds 5 --png captures/m2-frame-01.png
```

Replace `12345` with the intended chiaki PID. Selection requires `chiaki.exe`; multiple visible windows require explicit decimal `--hwnd`. No game input or settings are changed. Duration defaults to 5 seconds, accepts positive values up to 60, and cannot hard-bound a blocking GPU/close call. PNG is optional, must be directly under local `captures/`, and never overwrites an existing file.

The CLI reports bounded host-local timing aggregates and observed WGC frames; these are not decoded FPS or end-to-end latency. Window chrome/overlays remain captured. SDR is the supported experiment; no HDR tone mapping is validated.

The explicit isolated UI integration test captures only its own generated color window:

```powershell
.\build\debug\synthetic_capture_test.exe --run
```

This is deliberately excluded from ordinary CTest. It passed on the interactive desktop; the Codex sandbox's `CreateForWindow` call failed with `0x80070424`. Run desktop capture from the actual user session. See [M2 results and limitations](docs/m2-verification.md).

## Region Calibration and Change Detection

Try generated frames without a PS5 or capture permission:

```powershell
.\build\release\regions_debug.exe --demo
```

The current viewer uses **one selected region**. Draw the text rectangle directly over the game preview and click **OCR ba?lat**. Drawing again replaces the selection; there is no separate content-calibration step. The preview keeps updating while choosing, retaining a coordinate snapshot only during a drag. `R` (or `C`) reselects; Escape closes the viewer. A source-session/dimension change clears the selection. The live launcher uses baseline full-region pixels and timed OCR admission, without experimental glyph masks or category filtering. Original English OCR is shown; Turkish translation is not yet connected to this native window. Internal synthetic tests retain the portable pipeline's historical multi-region coverage.

The learned local OCR adapter is now available explicitly with `powershell -NoProfile -File tools/start-live-ocr.ps1 -OcrEngine local`; it reuses the separately frozen installed model and keeps it warm. The title banner identifies the engine and Start waits for model preparation. This remains an experimental source-recognition option, with about 1.2-1.4 s offline post-load timings on the small saved set; it has not passed a live PS5 accuracy trial. See [runtime limits and checks](docs/local-ocr-runtime.md). Turkish translation is not integrated into this window.

For an already connected game, `powershell -NoProfile -File tools/start-live-ocr.ps1` selects a single visible Chiaki process; `-TargetProcessId` and optional `-TargetWindowHandle` disambiguate. `-ValidateOnly` checks prerequisites without launching/capturing. A sandbox account may be unable to access another user's game window; run the existing launcher in the interactive user session. Never solve that by changing security settings.

After confirming that the intended chiaki window currently shows game content, use its explicit PID (and decimal HWND if needed):

```powershell
.\build\release\regions_debug.exe --pid 12345
```

This mode does not send game input or save images/settings. Region selections last only for the current run. A live trial produced detector events; the user confirms live cards update and tentatively reports a successful last-stable transition. This is preliminary behavior evidence, not measured detection accuracy. Sparse stdout diagnostics contain phase/count data and observed frame sequence progress at most once per five seconds; redirected diagnostics belong in ignored `logs/`.

Default detection observes at most every 100 ms and requires at least three similar observations spanning 250 ms. Full-resolution RGB comparison tolerates small noise; moving backgrounds may never stabilize, and brief or subthreshold subtitle changes may be missed. These defaults have no measured OCR accuracy guarantee.

The explicit owned-window UI test uses generated data only:

```powershell
.\build\release\regions_debug.exe --self-test --run
```

It is excluded from CTest and passed in Debug/Release. See [the M3 plan](docs/m3-plan.md) and [stabilization learning notes](docs/learning/region-stabilization.md).

## Local OCR Integration Fixtures

The portable OCR scheduler and optional Windows CLI provider are implemented. An isolated verified Tesseract 5.5.3 bundle and pinned English model passed generated line/block/blank fixtures; source-text/status UI integration is verified on generated demo content; game-screen OCR remains unverified. Dependencies stay under ignored `build/ocr-dependencies/` and are absent from a fresh checkout. See [engine provenance and results](docs/ocr-engine-verification.md).

```powershell
cmake --preset release -DCOMPANION_BUILD_WINDOWS_OCR=ON
cmake --build --preset release
ctest --preset release
$ocrExecutable = (Resolve-Path .\build\ocr-dependencies\tesseract-5.5.3\tesseract.exe).Path
$ocrModels = (Resolve-Path .\build\ocr-dependencies\tesseract-5.5.3\tessdata).Path
.\build\release\ocr_fixture_cli.exe --run --executable $ocrExecutable --tessdata $ocrModels
```

`--run` and explicit absolute paths are required; `--help` and ordinary CTest never launch the real engine. OCR defaults OFF in new CMake configurations and is independent of the capture option. The fixture harness renders only offscreen generated text, exports no images and prints safe status/count/duration fields. Provider invocation durations are not end-to-end translation latency.

To show OCR source text in the region demo, use the same explicit verified paths:

```powershell
.\build\release\regions_debug.exe --demo --ocr-executable $ocrExecutable --ocr-tessdata $ocrModels
```

Each region shows Turkish OCR status and selectable read-only source text. Pending work clears older text; reconfiguration invalidates prior results. Esc closes through asynchronous worker cleanup. See [UI verification and explicit generated tests](docs/ocr-ui-verification.md). Live game trials require a confirmed target; Turkish translation is not implemented.

## Experimental Subtitle Quality Mode

The user priority is faithful source text before Turkish translation. An explicit `--ocr-subtitle-mode` samples the calibrated region independently of full-region RGB stability, reports actual sample age and expires stale text. Add it to the region demo with both explicit OCR paths to exercise the new admission mode. Default mode is unchanged; these observations remain unverified. [Temporal presentation](docs/temporal-presentation-verification.md) shows an initial reading immediately, marks two matching acquisitions as temporal agreement, retains text through one empty/error without extending TTL, and clears after two consecutive empties or expiry. Repetition is not correctness; translation is absent.

`--ocr-subtitle-prepare` additionally selects the experimental bright-on-dark1080p `glyph_union_v2` profile; it is not a general polarity/layout detector. A contrasting white-backplate demo fails its V2 exact-text check. The video tool has corresponding `--subtitle-mode` and `--prepare-subtitles` switches. See [historical quality results](docs/subtitle-quality-results.md) and [promotion plan](docs/subtitle-quality-plan.md).

Explicit `--ocr-subtitle-profile glyph_mask_v3` selects component preparation that preserves original grayscale glyph edges with a fixed1px neighborhood and falls back to the original ROI for unsupported polarity. Video uses `--subtitle-profile glyph_mask_v3`. Old boolean flags stay V2; mixed/duplicate selectors reject and no flags still use baseline. [V3 verification](docs/source-fidelity-verification.md) corrects the retained two-line and unchanged white-backplate cases, but outlined text and false positives on text-free textures remain failures. The profile is experimental and not ready for automatic translation.

```powershell
.\build\release\regions_debug.exe --demo --ocr-subtitle-mode --ocr-subtitle-profile glyph_mask_v3 --ocr-executable $ocrExecutable --ocr-tessdata $ocrModels
```

[Future context requirements](docs/source-fidelity-plan.md) preserve whole observations, chronology and provenance, with separate bilingual checks for meaning, omissions, negation, names, numbers, conditions and tone. Context storage, scene detection and translation execution are not implemented; plausible context cannot certify or repair unknown OCR text.

The [next detector/recognizer comparison](docs/text-detection-decision.md) is proposed, with explicit [supply pins and limits](docs/text-detector-supply.json). Its dependency-free [stage probe](tools/text_detector_probe.md) prepares local geometry jobs and scores independently produced artifacts; it performs no learned inference or installation. Model supply still requires authorization. Passing fake artifact tests is not OCR quality evidence.

The opt-in [local corpus evaluator](tools/subtitle_quality.md) compares raw and production-native prepared pixels with the pinned engine, frozen local references, true CER/WER and separate negative counts. [Historical V2 corpus evidence](docs/subtitle-corpus-verification.md) reports eight prospective one-line exact prepared matches and one negative, while preserving the then-unresolved two-line failure. The later V3 results above record its correction. This is a small same-video still comparison, not general accuracy or event coverage.

## Optional Local Video Validation

`COMPANION_BUILD_VIDEO_VALIDATION=ON` together with Windows OCR builds the explicit `video_validation` diagnostic (OFF by default). It uses an explicitly supplied installed LibVLC, checked local previews/expected references and the existing OCR pipeline. User media and derived artifacts remain ignored. Current real gameplay samples exposed OCR misses and moving-background stabilization starvation; synthetic integration passes do not establish game readiness. See [method, results and limits](docs/video-validation.md). Ordinary CTest never opens the video.

## Layout and Contracts

| Path | Responsibility |
| --- | --- |
| `include/companion/` | Portable frame, source and region interfaces |
| `src/core/` | Immutable image storage, normalized geometry, owned cropping and temporal change detection |
| `src/adapters/mock/` | Deterministic manually pumped source with bounded outstanding frames |
| `src/adapters/windows/`, `include/companion/windows/` | Private C17 WGC bridge and public Windows-only C++ facade |
| `apps/debug_cli/` | Mock lifecycle demonstration |
| `apps/capture_cli/` | Explicit-target Windows capture and optional local PNG experiment |
| `apps/regions_debug/` | Win32 frozen-preview selection, generated demo and stable-crop display |
| `apps/ocr_fixture_cli/` | Opt-in offscreen English fixtures through the real OCR scheduler/provider |
| `tests/` | Layout, ownership, region, cancellation, error and restart tests |
| `.codex/agents/`, `tools/` | Agent roles, validation and selected public activity logging |
| `docs/` | Architecture, ADRs, learning notes and verification records |

Source methods are **single-owner-thread only**, with pull delivery and no application-owned workers/callbacks. Windows maintains internal capture workers. Mock/native sources track at most three outstanding immutable frames each; stop/cancel preserve retained CPU storage. Native callers must keep an owner-thread WinRT apartment alive through source destruction.

## Models and Live Agent Activity

See [agent workflow](docs/agent-workflow.md) for exact role/model assignments, startup instructions, trust requirements and the distinction between configured and runtime-verified routing.

From the repository root, watch selected public agent messages and labelled summaries:

```powershell
powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\tools\watch-agents.ps1
```

Use `-Once` for a snapshot. A script-free alternative is `Get-Content .\logs\agent-events.jsonl -Tail 40 -Wait`. The coordinator deliberately records relevant events; this is not an automatic subscription to every Codex event or internal reasoning. Logs are local and ignored by Git.

## Engineering References

- [Accepted architecture](docs/task-1-architecture.md) and [research evidence](docs/task-1-evidence.md)
- [Integration decision](docs/adr/0001-windows-first-external-chiaki.md)
- [Frame ownership and bounded delivery](docs/adr/0002-owned-frames-and-bounded-delivery.md)
- [Ownership/backpressure learning notes](docs/learning/frame-ownership-and-backpressure.md)
- [Task 2 verification](docs/task-2-verification.md)
- [Windows capture decision](docs/adr/0003-windows-capture-c-abi-bridge.md), [platform-boundary learning notes](docs/learning/native-platform-boundary.md) and [third-party notices](THIRD_PARTY_NOTICES.md)
- [Region pipeline decision](docs/adr/0004-regions-and-change-detection.md) and [M3 verification](docs/m3-verification.md)
- [Local OCR decision](docs/adr/0005-local-ocr-orchestration.md), [implementation plan](docs/ocr-plan.md), [provider feasibility research](docs/ocr-feasibility.md) and [real-engine fixture results](docs/ocr-engine-verification.md)

Keep secrets and local Chiaki configuration outside the repository. No source from chiaki-ng is vendored; preserve upstream notices and applicable source obligations if a future fork is distributed. Local checkpoint commits were authorized; the user deferred push. OCR payloads were extracted locally without installer execution, system installation or PATH changes and are not redistributed by this repository. Private machine/game details belong in ignored `.env`; all captured media and `docs/private/` are excluded from Git. Review Markdown before staging; `.env` is private handoff data, not an application configuration loader.

