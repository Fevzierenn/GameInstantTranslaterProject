# Original-Pixel Rectangle OCR Development Comparison

Date: 2026-11-08. Status: **exposed-development recognition/preservation gate PASS; overall quality gate OPEN**. User authorized continued offline implementation and comparison. Architecture was requested/configured as `gpt-6-astra`; implementation and independent review as `gpt-6.1-sol`. Routing is not independent runtime model attestation. This is exposed development data, not fresh validation, PS5 evidence or translation readiness.

## Implementation and freeze

[Reviewed source] New siblings `tools/ocr_axis_candidate_backend.py` and `tools/ocr_axis_candidate_bootstrap.py` preserve the old provider and its five bound sources unchanged. The new bootstrap differs only in its self-hash key, backend import and rewritten entrypoint. The new backend binds exactly six sources: itself, new bootstrap, unchanged supervisor/quality/probe helpers and `ocr_axis_crop.py`. The same import allowlist, dependency inventory, three conditional host-module records, native-origin checks and spawn guard are reused. No baseline module monkeypatch, additional import root, host enrollment or installation was introduced.

The detected crop callback extracts owned original-grayscale rectangle bytes under the [reviewed coordinate rule](text-detector-original-pixel-crop-candidate.md), replicates them to BGR for both existing recognizers, and records bounds, size, translation and grayscale pixel SHA256. Models, dictionary, detector settings, decoding, sorting and downstream normalization remain unchanged. The candidate explicitly rejects oracle jobs. No crop alternatives, margins, retries or output-selected repair are present.

New configuration SHA256: `9b7d2b6856323ed6ae78f2be5efdefba0f74411ee0c039930d65b8ddaef21be6`, ignored path `build/axis-candidate-20261108/config.json`. Coordinator comparison against the old configuration found only bootstrap/source identities and crop-policy changes. All six new and five original source hashes matched. This is a new immutable candidate, not a revised label on old results.

[Verified preparation] Final ignored ledger `build/axis-candidate-20261108/development-freeze-v2.json` SHA256 `f8f3458374c15e04b1710d5f72f3409753a59127d15d31428af6758066dfb03b` binds 99 artifacts including configuration, sources, scorer, original preparation, references, unchanged ROI bundles, saved baseline predictions and supply identities. Earlier ledger is superseded and retained. All 99 bindings were independently rehashed before execution.

## Predeclared development inventory

All six exposed stage cases already match retained cases by original ROI PGM bytes/dimensions plus original reference byte hash. The union is **36 jobs: 32 positive and four negative**, rather than 42 independent cases. There are 42 logical unique-retained/stage memberships and 43 original occurrences because the retained inventory itself contains one duplicate. All memberships are preserved; natural index 0 and synthetic index 32 remain included. Every job has `oracle_images=[]`.

Reuse the unchanged original reference-free bundles (35 jobs and one differently sized UI job). Freeze expected saved detected counts before execution: 39 total detected lines if detection repeats. Unexpected counts, geometry changes and failures remain explicit; no follow-up jobs are allowed. The budget is one serial pass: 36 detector evaluations, at most 576 detected learned evaluations and 576 sequential Tesseract calls, 30 seconds per whole job (1,080 seconds summed ceilings), two active Job processes, two inference threads, 512 MiB aggregate Job committed memory and 64 KiB serialized output. The 16-candidate limit is a failure boundary, not truncation permission.

## Verification before inference

[Coordinator and independent reviewer] Focused candidate behavior tests passed 7/7; crop-helper tests passed 14/14. Missing or tampered helper origin bindings reject, the exact source set is enforced, the two recognition arms receive the same crop, and the old five hashes remain unchanged. Independent source review found no blockers. The frozen scorer's eight fake checks passed; those checks are not recognition evidence.

[Observed local no-image diagnostic] The actual new bootstrap reached phase 25 with CPU models, origin/schema/dictionary checks and real Tesseract version invocation. Elapsed 11.3343703 seconds, peak aggregate committed memory 136,417,280 bytes, maximum active processes two, exit zero, assignment and cleanup verified, no limit/API/overflow event. This contains no image inference and is not accuracy or subtitle-latency evidence.

## Result

The frozen 36-job pass completed once after review and coordinator clearance. All jobs succeeded; no missing observation, unsupported result, timeout, resource limit, retry or inference after scoring occurred.

| Route | Exact positives | Character edits / reference chars | Word edits / reference words | Negative false positives |
| --- | ---: | ---: | ---: | ---: |
| Original perspective-crop learned baseline | 30/32 | 2/1264 | 2/236 | 0/4 |
| New original-pixel rectangle learned candidate | **32/32** | **0/1264** | **0/236** | **0/4** |
| New rectangle Tesseract control | 22/32 | 54/1264 | 23/236 | 0/4 |

The two previous learned regressions, opaque indices 0 and 32, are exact. No formerly exact learned observation or historically exact retained observation regressed. The three positive exposed-stage members are exact and their three negative members emit no text; these six are already in the 36-case union. Natural annotation uncertainty was not needed or resolved to score whole text. The Tesseract control remains a separately reported weaker route (old control was 23/32 exact, 73 character and 24 word edits); there is no output-selected engine switching.

Detector polygons, scores, axis boxes and selected order equal the saved baseline on every case. Expected counts repeated without discrepancy: 39 learned detected-crop evaluations and 39 sequential Tesseract invocations, zero oracle calls. The scorer and coordinator separately reconstructed all 39 crop byte hashes, bounds, sizes and translation matrices from unchanged original ROIs. The coordinator independently implemented normalization and Levenshtein recounting and reproduced exactness, character/word totals, negative false positives and preservation comparisons without publishing text.

Total summed Job elapsed time was 191.9908992 seconds; per-job range 5.008706–5.706336 seconds. Peak aggregate Job committed memory was 156,946,432 bytes, simultaneous processes at most two. All 36 reported assignment before resume, natural worker exit zero and verified cleanup, with no limit notification, API error or active-process overflow. Each job starts a fresh worker/model session; filesystem caches can be warm. These observations are offline execution evidence, not streaming/subtitle latency or a controlled performance comparison. Telemetry plus observed invocation does not independently attest every OS event.

All 99 bindings matched after execution. Frozen original sources also remain unchanged. No native source/CMake change or native build rerun; fresh validation remains unused.

## Artifacts and decision

Ignored numeric report `build/axis-candidate-20261108/numeric-report.json` SHA256: `7f9b6d283f070a3df98aa9efb1b20d8209a23ac293e78d6f7cb71a1f9e5d2306`. Prediction artifacts have SHA256 `f9ba581c72804befcdb7e7bfff68d342a5d4e366b6dd2e7fc5ba8f668b56fd56` and `1ce2606d54456b7b91a2f6b0d1f1b7f371ee5c248b998c09d92411522f4f3171`. Independent coordinator recount is `build/axis-candidate-20261108/coordinator-numeric-verification.json`; its script SHA256 is `679a3493305977488346196650d70333db1907454bccaaf580228378faaf1cd0`. Text, references and predictions remain ignored/private.

[Astra architecture interpretation] The frozen candidate passes the exposed-development recognition and retained-text preservation gate. This is a measured recognition improvement, rather than evaluation-tool progress. Keep candidate configuration `9b7d2b6856323ed6ae78f2be5efdefba0f74411ee0c039930d65b8ddaef21be6` unchanged and stop tuning. Detector identity and extraction hashes support the intended crop-path comparison, but do not isolate whether dimensions, endpoint sampling, extra background or removal of cubic warping caused the improvement.

Overall source-quality and confirmatory gates remain OPEN. The original strict containment 0/4 failed result is preserved as historical evidence, not overwritten or attributed as a newly measured result to this candidate. Natural support annotation remains uncertain. This small exposed corpus establishes no general accuracy, runtime replacement, live PS5/controller continuity or Turkish translation quality.

Next is independent, newly sealed confirmatory **preparation**, at least 12 positive and 12 negative cases under the established coverage contract, after this candidate freeze. Do not present the old reserve as confirmatory validation of the changed candidate. Freeze references, renderer-support masks, line association, scoring and budget before predictions, with implementer/annotation separation. Predeclare separate prospective complete support-cell containment, whole-positive exactness, no-text negatives and no-failure gates; verify raw extraction identity separately from recognizer-resize preservation. No fresh call is authorized merely by this architecture ruling; do not tune, retry or select outputs on the confirmatory set.
