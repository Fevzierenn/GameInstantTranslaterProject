# Region UI OCR Integration Verification

Date: 2026-10-28. Status: step 4 implemented and generated-content verification passed. The user resumed after the step 3 pause and authorized Turkish OCR status/source-text display in the existing region tool. No live game target was confirmed or captured for this step.

The existing scheduler, Windows provider and pinned local engine/model remain the implementation basis. Architecture is explicitly routed to Astra, implementation to Sol and independent review to a separate Sol reviewer. Routing does not independently attest runtime model identity.

## Scope

Preserve independent live/last-stable cards, consume/release stable crops before the next pipeline call, invalidate OCR on reconfiguration/source changes, display normalized source text and typed statuses, and keep shutdown responsive while the worker completes cancellation. Engine/model paths remain explicit; no engine discovery, installation, translation or persistence of recognized text is part of this step.

## Evidence

| Coordinator final check | Result |
| --- | --- |
| Debug / Release OCR ON configure/build/CTest | PASS, 29/29 each |
| Capture ON / OCR OFF Debug build/CTest | PASS, 19/19 |
| Capture OFF / OCR ON Debug build/CTest | PASS, 9/9 |
| Debug / Release explicit selection and fake-provider UI self-test | PASS each |
| Debug / Release explicit real-engine generated UI test | PASS each, exact source text in multiline control |
| Independent read-only Sol review | No remaining verified actionable finding |

Builds reported no warnings. Ordinary CTest exercises only help/parser guards and existing synthetic process/core tests; it launches no real OCR engine or desktop capture. Explicit UI checks use only their own generated window/content. No PS5 readability, translation, end-to-end latency or controller-continuity claim follows from these results.

The UI self-test preserves 40 selection/live-preview observations and 3 initial stable events, then exercises two consecutive three-region stable batches through `App::accept` with an active held OCR provider. Both batches admit all three crops and advance identities/previews without retaining pipeline allocations. Six gated fake-provider calls cover pending display, same-success restoration, multiline conversion, empty/error/reset/late behavior, fatal-state rendering/polling and focused-edit Esc while cleanup is held. The window remains serviceable until worker shutdown completes.

The real-engine UI check uses the previously pinned Tesseract/model and generated English demo text. It freezes frame updates after first stable submission, checks exact normalized text and CRLF multiline control content, preserves separate live/stable cards, then closes asynchronously. This is integration evidence for generated text only. Previous engine fixture provenance remains in [step 3 verification](ocr-engine-verification.md).

Review resolved a fatal-state bug: clearing the scheduler resets its region count, so rendering/polling must avoid region access while fatal. Tests now cover this path. Review also corrected a timing-dependent engine-test failure by freezing demo content before its automatic text transition and added the OCR-enabled three-region pipeline regression. Exceptional teardown marks closing before servicing messages.

## Run with the Existing Local Bundle

```powershell
$ocrExecutable = (Resolve-Path .\build\ocr-dependencies\tesseract-5.5.3\tesseract.exe).Path
$ocrModels = (Resolve-Path .\build\ocr-dependencies\tesseract-5.5.3\tessdata).Path
.\build\release\regions_debug.exe --demo --ocr-executable $ocrExecutable --ocr-tessdata $ocrModels
# Explicit generated engine/UI check (closes its own window):
.\build\release\regions_debug.exe --demo-ocr-test --run --ocr-executable $ocrExecutable --ocr-tessdata $ocrModels
# Fake-provider selection/lifecycle checks; no real engine:
.\build\release\regions_debug.exe --self-test --run
```

Both OCR path flags are required together. OCR OFF builds reject them clearly; no flags preserves OCR-disabled operation. Live capture still requires a separately confirmed explicit game target. Read-only source text is selectable and scrollable; recognized text and raw child diagnostics are not logged or saved. No screenshots were exported and no separate visual screenshot inspection is claimed.
