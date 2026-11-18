# Session Handoff

Updated: 2026-11-18. Turkish conversation; English engineering files. User selected GPT-6.1 Sol / medium for coordination, architecture, implementation and review; prefer one agent. No mandatory Astra manager/escalation. Configuration is not independent runtime identity attestation.

## Current Task and Live State

Improve recognition of **every visible text item inside ONE user-selected region**, including HUD, names, numbers, punctuation and repetitions. No category/confidence deletion, guessed words, inferred clipped suffixes or subtitle-only completeness claims.

The better local OCR motor is now connected as an **experimental opt-in** native adapter. The launcher default remains Tesseract; use `-OcrEngine local` explicitly. Turkish translation is **not yet connected to the native window**. Do not describe capture activity or nonempty OCR as a successful read.

Latest desktop evidence: Chiaki is open but shows its device-selection screen, not an active game stream. No new local-engine live capture was started. Asked the user to reconnect and report when game imagery is ready. Keep this handoff pending; do not connect accounts, wake the console, send game input or change security settings on their behalf.

NEXT: after a current game target is confirmed, open the local-engine viewer in the interactive user session, let the user select one complete region, and compare visible source against actual OCR. Measure missing/extra words/lines and delay. Only then connect accepted/confirmed source to DeepL. Game/controller/TV continuity must be preserved and checked separately.

## Implemented Runtime

- Windows LocalOcrProvider owns one warm process, explicit inherited handles and a kill-on-close Job (one process,512 MiB). Suspended creation/assignment/membership precede resume. No shell/model download/network fallback or comparison Tesseract subprocess. Packed gray ROI and bounded UTF-8 text are framed over pipes; no live image files or raw-text logs.
- Construction/model readiness is worker-owned and bounded to 30 seconds; the UI keeps processing and disables Start/Enter until ready. Requests respect deadline/cancellation and immutable core identities. Cancellation retires the stream; a fresh request can restart bounded startup. Local acquisition/display age cap is 3500 ms versus Tesseract 1500 ms, with age visible; this is not a real-time guarantee.
- Single selection: draw directly on the updating preview, start OCR; a new rectangle replaces the previous one. R/C reselect and invalidate results; session/dimension changes clear calibration. Drag retains only its coordinate snapshot. Portable multi-region contracts remain for internal compatibility, not public selection.
- `tools/start-live-ocr.ps1 -OcrEngine local [-TargetProcessId ...]` reuses ignored `build/ocr-local-20261118/stream-config.json`. `-ValidateOnly` checks prerequisites without launch/capture. The normal sandbox account cannot access the user's Chiaki window; the earlier authorized interactive-user launch worked. No automatic duplicate viewer close or engine fallback.

[Runtime contract and checks](local-ocr-runtime.md), [roadmap](roadmap.md).

## Actual Recognition Evidence and Limits

Same 18 exposed saved video frames: 13 complete references (9 written,4 true blanks),5 boundary-partial unscored. Learned detection+recognition scored 9/9 written observations exact and 0/4 blank false positives; direct native Tesseract control was 3/9, detector+Tesseract on identical crops 7/9. References are assistant annotations, not holdout/user acceptance. Two partial-edge inputs still emit no detection; all-visible-region completeness is NOT solved. [Comparison](ocr-local-candidate-result.md).

Native adapter fixture: Debug and final direct Release processed all 18, scored 13/13 complete references exact, zero failures and zero retained gray bytes. Final Release initial request including startup 6518 ms; later requests median1236 ms, range1187-1368 ms. These are offline timings, not PS5-to-display. An earlier interrupted outer fixture wrapper timed out at120 s; not a pass and cause unestablished. A single-case and full direct run subsequently passed without source/deadline changes.

Prior bounded warm batches matched cold text/geometry18/18, post-load median1.499 s; earlier cache error and oversized-batch30 s timeout are retained separately. Manual adaptive thresholds and engine Sauvola did not improve both fidelity and negatives. Previous subtitle-only wide-ROI negative counts included real HUD text and cannot justify deleting it. [Full-region control](ocr-full-region-result.md), [adaptive result](ocr-adaptive-probe-result.md).

Current local runtime was separately frozen after fresh signature/publisher/hash verification of the same three finite host components. Earlier Kaspersky paths were relocated/updated, not established as uninstalled. No security settings were changed; original candidate sources/freezes remain unchanged. Private evidence under `build/ocr-local-20261118/`, including hashes, raw predictions, comparisons, failed attempts and labelled native numeric summaries.

## Translation State

DeepL Free endpoint, persistent transport, requested quality_optimized and context on are the last verified private settings. Context on/off is user-selectable; on sends at most four earlier confirmed original sources within3072 body bytes. Mixed10-pair comparison did not establish a winner. Warm historical video request median251 ms (42 translated observations/60 samples) excludes startup/OCR/display and is not PS5 evidence. [DeepL contract](deepl-provider.md).

Persistent DeepL lifecycle/deadline/cleanup reporting was hardened and covered by15 local tests. A retained successful warm worker correctly reports cleanup_verified=false; actual teardown checks emptiness/exit/I/O completion. Request budget includes spawn/write/read, with separate cleanup overhead; it is not a hard OS-wide end-to-end bound. Historical antivirus/TLS root-cause claims remain unproved.

Gemini remains explicitly DISABLED; preserve `build/translation-context/gemini.disabled`, never call/retry/remove the marker without explicit reauthorization. Argos quality was rejected; Qwen's first request failed and its owned service was stopped. Do not silently retry those branches or read credentials/.env. No account, paid upgrade, new installation or media upload is needed for the current step.

## Validation and Repository

Latest complete Debug/Release builds pass without warnings; CTest86/86 each. Both explicit generated owned-window suites pass, including single-selection readiness/Enter gating. Stream Python tests15 pass. Native fake-child tests cover reuse, multiline/empty output, identity, malformed/oversize/UTF-8/wrong-ID, stalled I/O, cancellation/restart, owned exit and image release. Ordinary CTest never loads the real model/captures the desktop/calls an API. Synthetic checks are not PS5 proof.

User authorized local commits and continued work; no push. Checkpoints: `7ecf29c` Sol policy, `3e85d60` DeepL lifecycle, `c6c2a96` single selection, `36ac0cd` OCR comparisons, `381f59f` streaming local adapter. This handoff refresh records the live prerequisite after those commits. Private media, credentials, inventories, outputs and logs stay ignored/untracked; only sanitized engineering artifacts were committed.

## Retained Foundation

Windows-first English PS5 text to Turkish; mobile later. Portable C++20 core/private Windows C17 bridge, external chiaki-ng, immutable owned frames and worker/UI thread ownership remain. [Architecture](task-1-architecture.md), [ADRs](adr/).

Historical user-reported M0 TV/controller session passed for that setup; M2 observed245frames/5.01s and1920x1080PNG, neither proves current translation latency. [M0](m0-status.md), [M2](m2-verification.md), [OCR UI](ocr-ui-verification.md). V3 retained-still successes do not override failed general/outlined-text/negative validation. [Source fidelity](source-fidelity-verification.md). Pinned engine remains under ignored `build/ocr-dependencies/tesseract-5.5.3/`; hardware evidence GTX1650/4GiB VRAM and about16GiB RAM is historical, not new inventory.

Earlier detailed handoff history is preserved in Git (`381f59f:docs/current-state.md`) and linked evidence documents; reuse it when needed rather than repeating completed research.
