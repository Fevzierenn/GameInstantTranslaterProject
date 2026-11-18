# Opt-in Local OCR Runtime

Date: 2026-11-18. The single-region native viewer can now use the installed learned OCR model through a worker-owned streaming adapter. This is an experimental option, not the default and not evidence of live PS5 accuracy or Turkish translation integration.

## Ownership and Protocol

LocalOcrProvider in the Windows adapter owns one process, one kill-on-close Job and explicit inherited stdin/stdout/NUL handles. Process creation is suspended, assignment/membership checked before resume; maximum one process and 512 MiB committed Job memory. The model uses the existing CPU/two-thread policy and separately frozen source/module/model/host identities. No shell, download, network fallback or comparison Tesseract child is used. Portable core types remain unchanged.

Construction and initial model readiness wait occur on the OCR worker, bounded to 30 seconds. The UI keeps processing messages, shows model preparation/failure, and disables Start/Enter until readiness succeeds. Construction has no core stop token; close during startup can wait for that bounded factory task. Recognize obeys the caller's deadline and stop token. Cancellation or malformed output retires the owned process; subsequent requests can restart it. A restart's startup can span individual caller timeouts without sending an image before READY, with a separate 30-second total startup bound. Local overlapped I/O is cancelled/reaped before its buffers are released; no hard OS-wide scheduling guarantee is claimed.

The parent writes a bounded ASCII header (request ID, width, height, exact byte length) and packed immutable gray pixels. The child validates extents (maximum 1920x1080), processes all detector survivors within the existing bounded candidate policy, preserves recognized line order and emits a length-framed UTF-8 reply with the same request ID. No source image files or raw-text logs are written by the stream. Failed/oversized/malformed output is an explicit error, not truncated success. No confidence/category cleanup, guessed words or engine fallback.

The native provider binds each result to the original OcrIdentity. The existing scheduler rejects obsolete session/generation/epoch/sequence results and owns the image ledger. Only one request is active and the core retains latest pending inputs. For this opt-in local trial, acquisition age and display expiry are 3500 ms rather than the Tesseract option's 1500 ms; sample age remains visible. This accommodates measured processing time and does not establish real-time readiness. Preparation masks and Tesseract path flags cannot combine with the local mode; the entire selected ROI remains the source.

## Running It

With the existing verified local configuration and a confirmed connected Chiaki game, from an interactive user PowerShell:

```powershell
powershell -NoProfile -File tools/start-live-ocr.ps1 -OcrEngine local
```

The default launcher engine remains tesseract for explicit comparison. There is no automatic fallback if local prerequisites fail. Add -TargetProcessId when needed; use -ValidateOnly for a no-launch/no-capture prerequisite check. The sandbox account can lack access to the user's Chiaki window; launch in the user's interactive session rather than changing security settings. Never close another viewer automatically.

The window title banner identifies local OCR, shows preparation, then lets the user draw one replaceable rectangle and start. R/C invalidate/reselect; Escape closes. Original English appears below. Turkish output is not connected in this increment.

Native equivalent: regions_debug with --pid, --ocr-subtitle-mode and all three absolute paths --ocr-local-python, --ocr-local-bootstrap, --ocr-local-config. Configuration is private under build/ocr-local-20261118/stream-config.json; source/model/host bytes are bound and checked. A source change requires a separate new freeze; do not edit existing evidence in place.

## Verification

Debug/Release complete builds passed without warnings; full CTest 86/86 each. Generated owned-window suites passed in both, including model-readiness Enter gating. Python stream/binding tests: 15 pass. Native fake-child cases cover persistent reuse, multiline/empty output, complete identity, malformed/wrong-ID/invalid UTF-8/oversize replies, backend failure, stalled reads/writes, cancellation, restart for a new identity and owned child exit/image release. Ordinary CTest never loads the real model, captures a game or calls an API.

An explicit native Debug fixture processed all eighteen saved real-video ROI images through the adapter/scheduler: 13/13 fully referenced cases exact (nine written, four truly blank), five partial cases unscored, zero failed and zero retained gray-image bytes at shutdown. Final direct Release fixture repeated this result. The first Release attempt inside an interrupted outer invocation timed out at 120 seconds; cause was not established. A single-case check then passed and the full direct Release run passed without a source change or deadline increase. Keep the timeout separate from passes.

Successful final Release observed timings: first request including initialization 6518 ms; subsequent seventeen requests median 1236 ms, range 1187-1368 ms. This is offline provider/scheduler timing, not PS5-to-display latency. Numeric evidence from the direct tool output, executable/config/corpus hashes and an explicit transcription label are in build/ocr-local-20261118/native-release-summary.local.json. Earlier Debug stdout is retained privately in native-debug.local.log. The failed interrupted wrapper did not preserve a successful final raw stdout log; do not claim otherwise.

These fixtures reuse exposed assistant-annotated data; they are not a held-out quality test. Two of the five boundary-partial cases still emit no text. Complete all-visible-region coverage and live subtitle recall remain open. Existing cold/warm comparison freezes and results are unchanged; see ocr-local-candidate-result.md.

## Next Acceptance

Confirm a current live game target and repeat the user's selected region with this explicitly selected local engine, comparing visible source with output. Record source errors, missed/extra lines and actual acquisition-to-display timing; do not call process activity a successful read. Keep short subtitle events, multiple lines and clipped selections in the denominator. Only after source acceptance connect confirmed source to DeepL. Do not claim flawless OCR, automatic Turkish translation or sustained TV/controller continuity from these offline fixtures.
