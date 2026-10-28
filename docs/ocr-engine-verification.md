# Real-Engine Generated Fixture Verification

Date: 2026-10-28. Status: step 3 passed. Evidence is generated offscreen English text, not PS5 imagery. The user authorized continuing after the step 1/2 checkpoint; push was subsequently deferred explicitly. Local checkpoint `0cf9178` contains steps 1/2; this step adds the real-engine harness and supply evidence.

## Supply and Provenance

The concrete supply route is a project-local extraction under ignored `build/ocr-dependencies/`. No installer, MSI installation action, registry update, system-wide installation or PATH modification was performed. No dependency payload is tracked or redistributed.

The [official Tesseract 5.5.3 release](https://github.com/tesseract-ocr/tesseract/releases/tag/5.5.3) hosts `tesseract-ocr-w64-setup-5.5.3.20260724.exe` (26,573,224 bytes). Its downloaded SHA-256 matches the GitHub release asset digest: `bee9e3434bd94fd65387d9be28cd467a41f61b1275383b55b0f59a1331270ae4`. This newer concrete release evidence supersedes the earlier feasibility note's assumption that no suitable Windows bundle was selected; the older downloads guidance alone was insufficient.

Because full 7-Zip was not installed, the official 7-Zip 26.05 x64 MSI was read with `MsiOpenDatabaseW` in read-only mode and `MsiRecordReadStream`; inbox `expand.exe` unpacked its embedded CAB. Only the full `7z.exe`, `7z.dll` and license were copied into the local tool directory. That verified tool then extracted the Tesseract NSIS archive without executing the installer. The MSI hash also matched its GitHub release asset digest. The read-only extractor and extraction logs are ignored local tooling, not a general project installer.

English is pinned to `tesseract-ocr/tessdata_fast` tag `4.1.0`, revision `65727574dfcd264acbb0c3e07860e4e9e9b22185`. The [pinned model](https://raw.githubusercontent.com/tesseract-ocr/tessdata_fast/65727574dfcd264acbb0c3e07860e4e9e9b22185/eng.traineddata) is 4,113,088 bytes, SHA-256 `7d4322bd2a7749724879683fc3912cb542f19906c83bcc1a52132556427170b2`. This is a locally computed hash of bytes from a pinned upstream revision; no independent upstream SHA-256 manifest was established. The model was supplied separately rather than relying on the installer's mutable model download.

[The sanitized manifest](ocr-engine-manifest.json) records URLs, revisions, sizes, hashes, the engine executable and all 55 matching archive-root DLLs. Static PE inspection found AMD64 `0x8664` for the engine and all DLLs, with imports resolvable by same-bundle filenames or Windows System32/API sets. This is static import evidence, not instrumentation of every runtime-loaded module path. The bundle retains its matching GCC/runtime, Leptonica, codec, archive and curl libraries; none were borrowed from the build toolchain. Tesseract/model are Apache-2.0 and Leptonica is BSD-style; no complete redistribution license audit or redistribution approval is claimed.

## Runtime and Fixture Results

Coordinator checks returned exit 0 for both `--version` and explicit-directory `--list-langs`:

- Engine: `tesseract v5.5.3.20260724`.
- Leptonica: `1.87.0`.
- Available languages in the supplied directory: exactly `eng`.

`ocr_fixture_cli` creates a memory DC and 1000x240 top-down DIB, checks Arial face selection, renders 48-pixel regular non-antialiased text and checks bounds/ink. It creates no window, uses no screen capture and exports no image. Each frame passes through the actual scheduler-owned grayscale conversion and Windows CLI provider. Successful UTF-8 output is normalized by the scheduler before exact comparison. Blank recognition must succeed with an empty result; errors cannot masquerade as a matching blank.

| Fixture and known expected text | PSM | Debug | Release |
| --- | --- | --- | --- |
| Single line: `GAME TEXT READY` | 7 | PASS, exact match, 15 bytes | PASS, exact match, 15 bytes |
| Block: `OPEN THE GATE` then `FOLLOW THE ROAD` | 6 | PASS, exact match, 29 bytes | PASS, exact match, 29 bytes |
| Blank white image | 6 | PASS, success with 0 bytes | PASS, success with 0 bytes |

Each build ran one invocation per fixture: 3/3 each, exit 0. Observed provider invocation durations in milliseconds were Debug line/block/blank 199.703/191.593/217.940 and Release 210.064/195.353/207.724. These include child startup and cleanup, exclude rendering/region stabilization/translation/display, and were collected alongside other verification processes. They are individual observations, not a latency distribution, performance target or end-to-end measurement. Recognized text, raw child diagnostics, screenshots and machine/account settings were not logged; the table lists only generated expected text.

## Build, Review and Limits

| Coordinator final check | Result |
| --- | --- |
| Debug, capture ON / OCR ON configure/build/CTest | PASS, 23/23 |
| Release, capture ON / OCR ON configure/build/CTest | PASS, 23/23 |
| Debug, capture OFF / OCR ON configure/build/CTest | PASS, 9/9 |
| Opt-in actual-engine fixtures, Debug and Release | PASS, 3/3 each |
| Independent read-only Sol review | No remaining actionable finding |

Builds reported no warnings. Ordinary CTest never runs the real engine: four new tests cover help, required flags, explicit `--run` and relative-path rejection. The unchanged portable-only configuration passed 4/4 in step 2; it was not repeated for this optional Windows harness change.

Implementation was explicitly routed to Sol, with separate Sol read-only supply research, isolated extraction work and independent review. Runtime model identity is not independently attested. Review found one diagnostic issue: immediate scheduler image-admission failure has no worker completion, so the harness must inspect terminal region state instead of reporting an eight-second owner watchdog. This was fixed; such failures now report their safe typed status and `recognize_ms=not_invoked`. The prior adapter cleanup qualification for Windows kernel/driver malfunction remains applicable.

UI source-text/status integration is not implemented. No live PS5 capture, controller/account action, brief-subtitle/moving-background trial, translation, general OCR-accuracy benchmark or sustained resource measurement was performed. Exact results depend on these fixtures, font, binary and model. Local ignored dependencies are not part of Git backups and must be recreated or separately backed up if lost.

## Reproduce with the Supplied Local Bundle

```powershell
cmake --preset release -DCOMPANION_BUILD_WINDOWS_OCR=ON
cmake --build --preset release
ctest --preset release
$ocrExecutable = (Resolve-Path .\build\ocr-dependencies\tesseract-5.5.3\tesseract.exe).Path
$ocrModels = (Resolve-Path .\build\ocr-dependencies\tesseract-5.5.3\tessdata).Path
.\build\release\ocr_fixture_cli.exe --run --executable $ocrExecutable --tessdata $ocrModels
```

The dependency directory is local and ignored; a fresh checkout does not contain it. Do not substitute an unverified executable/model silently. The manifest pins the verified supply route; this harness does not download or discover an engine.
