# Local English OCR feasibility

Research date: 2026-10-24. Design evidence only; no OCR implementation, installation, model download, private capture inspection or PS5 recognition trial. Research was explicitly routed to Sol; the tool runtime does not independently attest the serving model identity.

2026-10-28 update: the historical missing-provider and supply observations below are superseded by [controlled adapter tests](ocr-process-verification.md) and [real-engine fixture evidence](ocr-engine-verification.md). The official 5.5.3 release now provides the inspected Windows asset; it was extracted locally and verified with a pinned English model. Preserve the earlier probes as dated evidence, not current prerequisites. No PS5 recognition or system installation has been performed.

## Decision support

Use an opt-in external Tesseract CLI provider for the first implementation proposal. It preserves the unpackaged MinGW application and allows a supervised child-process deadline. No usable provider has yet been demonstrated on this machine. Windows.Media.Ocr remains a future packaged-app option; successful COM activation alone does not establish supported desktop deployment.

## Observed environment

- Existing `src/adapters/windows/bridge.c` uses C17, COM vtables, HSTRING and `RoGetActivationFactory`; core stays independent of Windows types.
- Actual debug cache selects the existing standalone MinGW compiler and Ninja. GCC search paths report version 16.1.0. MinGW contains `roapi.h`, `windows.graphics.imaging.h` and `windows.globalization.h` under `x86_64-w64-mingw32/include`, but a targeted file search found no `windows.media.ocr.h`.
- The standard Windows Kits/10 directory contains UnionMetadata only; no SDK Include tree was found there. This is a targeted-path observation, not an exhaustive disk inventory.
- Coordinator's environment observations: CMake 4.4, Ninja 1.13, Python 3.14; no usable .NET SDK; Tesseract absent from PATH and checked standard Program Files locations; no reported pytesseract/easyocr/rapidocr/onnxruntime Python packages. These checks do not rule out an explicitly supplied portable installation elsewhere.
- Isolated ignored `build/ocr-probe/probe.c` compiled with `gcc -std=c17 -Wall -Wextra -Wpedantic ... -lruntimeobject`. It returned `RoInitialize=0x00000000`, `GetCurrentPackageFullName=15700` (no package identity), and `OcrFactoryIInspectable=0x00000000`. No recognizer was created, image recognized, language inventory queried or user-profile language preference read. Build output is local capability evidence, not PS5 OCR evidence.

## Windows.Media.Ocr

Microsoft explicitly requires package identity for desktop use of this namespace. The present unpackaged executable therefore has an unsupported deployment shape even though the activation factory is available. Adding identity/packaging is separate scope. [Microsoft namespace documentation](https://learn.microsoft.com/en-us/uwp/api/windows.media.ocr?view=winrt-26100).

The API accepts `SoftwareBitmap` asynchronously and exposes recognized lines/words. Available languages are device-dependent; use explicit English language selection and handle a null `TryCreateFromLanguage` result. Do not infer English OCR availability from OS UI language. Query `MaxImageDimension` at runtime and validate both image dimensions rather than assuming a universal numeric limit. [OcrEngine](https://learn.microsoft.com/en-us/uwp/api/windows.media.ocr.ocrengine?view=winrt-26100), [recognition](https://learn.microsoft.com/en-us/uwp/api/windows.media.ocr.ocrengine.recognizeasync?view=winrt-26100), [language creation](https://learn.microsoft.com/en-us/uwp/api/windows.media.ocr.ocrengine.trycreatefromlanguage?view=winrt-26100), [dimension property](https://learn.microsoft.com/en-us/uwp/api/windows.media.ocr.ocrengine.maximagedimension?view=winrt-26100).

C17 COM interoperability is structurally consistent with the existing private bridge, but requires authoritative OCR ABI declarations, generic async/result/vector interfaces and bitmap-buffer handling. Existing capture headers do not supply that missing OCR contract. Neither a full OCR C17 compile nor usable English runtime capability has been verified. A hand-declared activation IID in a tiny probe is not a production OCR binding.

Exact missing prerequisites: supported package identity/deployment decision, suitable SDK/generated OCR ABI declarations compatible with the selected compiler, an installed English recognizer verified through explicit language creation, and a synthetic bitmap recognition/async lifetime check. No .NET dependency is inherently required for a native bridge.

## External Tesseract

The pinned 5.5.3 manual documents stdin input, stdout output, explicit `--tessdata-dir`, English `-l eng`, LSTM `--oem 1`, and segmentation modes including block 6 and line 7. It also documents an optional OpenMP thread limit. This is an API reference, not evidence of an installed runtime. [Pinned manual](https://github.com/tesseract-ocr/tesseract/blob/5.5.3/doc/tesseract.1.asc).

The current official latest release is 5.5.3, whose release notes include traineddata deserialization memory-safety fixes. Evaluate an explicitly versioned 5.5.3 build for later authorized provisioning. The upstream downloads guide says no official recent Windows installer is provided; its third-party list is not evidence that a listed bundle matches the latest release. A selected third-party bundle requires its exact source URL, version, hash and license/dependency inventory before approval. No Windows bundle has been selected or downloaded. [Official 5.5.3 release](https://github.com/tesseract-ocr/tesseract/releases/tag/5.5.3), [Windows downloads guidance](https://tesseract-ocr.github.io/tessdoc/Downloads.html).

An initial command shape is `tesseract stdin stdout --tessdata-dir <directory> -l eng --oem 1 --psm 6`. Send a complete encoded image, close stdin, and capture stdout separately from stderr. PNM input is documented; an owned grayscale P5 PGM payload avoids an image codec dependency. Confirm that exact chosen binary accepts binary PGM stdin before integration. [Input formats](https://tesseract-ocr.github.io/tessdoc/InputFormats.html).

Process spawning and model loading add per-request work; latency is unmeasured. Do not apply published example timings to this game. A child boundary permits supervised termination, but pipe I/O, cancellation, child exit, result size and cleanup must all be bounded; terminating only a waiting thread is insufficient. These are design requirements, not tested provider behavior. Keep raw OCR text/image contents out of routine logs.

Exact missing prerequisites: an authorized, explicitly located Windows executable with all required matching DLLs (including Leptonica/runtime dependencies); compatible `eng.traineddata`; version/model provenance and hashes; `--version`/`--list-langs` checks; and synthetic stdin/stdout, error, timeout and cancellation verification. `osd.traineddata` is unnecessary for the proposed non-OSD mode. Python wrappers alone do not provide the executable. Upstream points Windows users to third-party binaries or building; no inspected portable bundle is currently available here. [Installation guidance](https://tesseract-ocr.github.io/tessdoc/Installation.html).

Tesseract is Apache-2.0 licensed. Any redistributed executable/model bundle still needs its actual license/notices and dependency inventory checked when a bundle is selected. This research does not approve a redistribution package. [Upstream manual](https://tesseract-ocr.github.io/tessdoc/).

ONNX/Paddle is deferred: no installed runtime/model evidence makes it a smaller first-provider prerequisite set. No comparative recognition-quality claim is made.
