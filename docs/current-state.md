# Session Handoff

Updated: 2026-11-18. Turkish conversation; English engineering files. User selected GPT-6.1 Sol / medium for coordination, architecture, implementation and review; prefer one agent. No mandatory Astra manager/escalation. Configuration is not independent runtime identity attestation.

## Current Task and Live State

Improve recognition of **every visible text item inside ONE user-selected region**, including HUD, names, numbers, punctuation and repetitions. No category/confidence deletion, guessed words, inferred clipped suffixes or subtitle-only completeness claims.

The better local OCR motor is now connected as an **experimental opt-in** native adapter. The launcher default remains Tesseract; use `-OcrEngine local` explicitly. Turkish translation is **not yet connected to the native window**. Do not describe capture activity or nonempty OCR as a successful read.

Latest increment: an opt-in `-OcrEngine local -LocalProfile sensitive` is prepared and native-tested. It changes only detector pixel threshold0.3 to0.2, preserving selected-region geometry, pinned models, per-request integrity checks, bounds and deadlines. On the exposed9-frame audit it restores one comma: known items9/18 exact (baseline8/18), subtitles6/6 (baseline5/6), still7 missed small/stylized items. The three-case reserved slice is unchanged. This is not general accuracy or a small-text recall solution. [Profile/evidence](ocr-sensitive-profile.md); private user report `build/ocr-region-recall-20261118/sonuc.html`.

The same18-input native region fixture passes Debug/Release:13/13 scored exact, zero operation failures/retained gray bytes;5 boundary-partial cases remain unscored. Three full1080p Python-output parity cases give baseline2/3 versus sensitive3/3 in Release; the canonical prepared profile also passes3/3. These are output-parity references, not full-region human truth. Startup includes model readiness; warm observed requests remain roughly1.4-1.8 s, so no latency improvement is claimed. No PS5 capture, install, API or default-engine/profile switch occurred. Seven profile tests pass; focused Debug suites3/3 and Release profile suite1/1 pass. No native source changed.

The private canonical profile is already present at `build/ocr-local-20261118/stream-config-sensitive.json`, hash353204f366beb9075f8da4d99754f9fd7b9b1a6711938aadb70245ed7c1007f7. Its receipt leaves live acceptance false. `tools/ocr_local_profile.py` reproduces it from the verified baseline only if the output does not exist; do not overwrite or repeatedly regenerate it. Launcher `-ValidateOnly` passed without launch/capture. Never combine `LocalProfile sensitive` with a custom `LocalConfig`, and never silently substitute it for Tesseract.

Latest milestone: a9-frame full-image fidelity audit is COMPLETE, including assistant visual references and four rejected challengers. Existing local OCR matched8/18 confidently readable items exactly and missed7; the other3 differences are a comma, name case and monetary layout whitespace. Five of six subtitle observations matched exactly. These are small exposed diagnostic counts, NOT general accuracy:7 frames have partial references, only2 have complete-region references (both exact), and none is a verified natural negative. The audit does not measure the user's narrower live ROI. [Method/results](ocr-fidelity-audit.md). Private user-facing entry: `build/ocr-fidelity-audit-20261118/sonuc.html`, linking source/reference/OCR comparisons.

Detector1280, detector1920, full-plus-overlapping-tiles and unclip2.0 did not improve overall development fidelity; none was promoted. The1920 backend-error cause is unestablished. A pinned Tesseract PSM6 full-frame control also ran on the same9 images with verified cleanup, but its different grouping and input scope do not establish native default accuracy or justify switching engines. Eight synthetic evaluator tests pass in one new CTest suite. No install, API call, security change, live capture, native code or runtime default changed in this milestone.

The user-requested offline report is COMPLETE for the frozen250 ms full-frame sampling schedule across all three supplied videos. PS5 is unavailable; no new live capture or game input occurred. Private deliverables: `build/video-report-20261118/rapor.html`, `rapor.txt`, per-video `ocr-turkce.txt`, raw `all-samples.local.jsonl` and separate retry records. Inputs, outputs, credentials and thumbnails remain ignored. [Method and limits](video-ocr-report.md).

Verified results:6726 scheduled samples (760 Franklin,3966 long GTA,2000 RDR2),3782 exact consecutive-result intervals,3498 nonblank intervals translated from2789 unique exact sources. Original archives contain6709 successful operations and17 timeouts; all17 retries returned results, with zero remaining operation errors. This is NOT a recognition accuracy score. Empty results do not prove no visible text. Full-region completeness remains unproved, especially small text and content visible under250 ms.

Continuous decoded ranges and the global sample/frame schedule were checked for gaps/duplicates. Three fractional-fps boundary omissions were caught and filled explicitly. Executed segment v1 source was archived privately; its boundary calculation was corrected only after all producers finished and covered by a regression test. Container frame estimates exceeded decoded EOF by1/2/1 frames respectively (11386/11387,59478/59480,29998/29999); all scheduled OCR samples exist, but no exact container-frame-count pass is claimed. All3782 report thumbnail references exist and all nonblank intervals have successful translations.

Transport interruptions retained flushed prefixes and resumed only uncovered ranges. Periodic report-mode source/model checks preserve the frozen local model; interrupted prefixes have no orderly final origin check, so all-session verification flags remain false. No elapsed times from interrupted scans are live benchmarks. DeepL Free translated exact unreviewed OCR strings under the explicit user-requested batch protocol, without previous-scene context, correction or media upload. Gemini stayed disabled. A portable FFmpeg download was proposed but not approved/performed; no new install occurred. A bounded process-scoped system-awake request was released after completion; no persistent power/security settings changed.

Validation: seven synthetic report/protocol tests,15 report-backend tests and15 persistent lifecycle tests pass through three focused CTest suites. Debug/Release configurations regenerated successfully; two new suites are registered. Earlier full86/86 Debug/Release results remain historical, not a claimed new full88-test run. No native source changed in this report task.

NEXT: improve small/stylized detection/layout fidelity and measure the native latency stages before claiming real-time readiness. The sensitive profile is an exposed-data punctuation gain, not a live-region acceptance pass. Preserve per-request integrity/deadline policy unless a separately documented change is reviewed. Live acceptance still requires a newly confirmed game target and visible-source comparison; TV/controller continuity must be checked separately. Native Turkish translation remains unconnected; do not infer live acceptance from offline reports.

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
