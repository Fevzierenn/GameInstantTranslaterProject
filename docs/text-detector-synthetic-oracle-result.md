# Synthetic Regression Oracle Result

Date: 2026-11-08. Status: **one authorized synthetic job completed; quality gate OPEN**. The user explicitly approved the synthetic-only amendment to the [prepared diagnostic](text-detector-oracle-preparation-result.md). Sol was requested/configured for execution and the saved-support audit; Astra for architecture interpretation. Runtime model identities are not independently attested. Natural unique index 0 remains unsupported for support annotation and received no new inference.

## Frozen execution and text results

[Observed local execution / verified artifacts] The unchanged provider processed exactly one job, opaque unique index 32, once. It performed two oracle crop evaluations and its inseparable detected learned/Tesseract arms. Expected two detected lines and two oracle outputs were present. All 30 preparation bindings matched before and after execution; configuration, provider sources, models and dictionary were unchanged. No retry, output selection, reference edit or additional oracle crop was used.

| Whole-observation route | Exact | Character edits / reference chars | Word edits / reference words |
| --- | --- | --- | --- |
| Original-pixel oracle lines, fixed 3px padding | Yes | 0/72 | 0/14 |
| Detected learned crops | No | 1/72 | 1/14 |
| Detected Tesseract control | No | 1/72 | 0/14 |

Both repeated detected output arrays equal their saved retention baselines. The coordinator independently recalculated normalization, exactness and character/word Levenshtein distances in memory and reproduced these numbers without publishing text.

Job elapsed time was 12.264993 seconds, peak aggregate committed memory 154,304,512 bytes, maximum simultaneous processes two. Cumulative Job processes were three because descendants were sequential. Assignment before resume, natural worker exit and cleanup were reported; worker exit was zero, with no limit notification, API error or observation overflow. Limits remained 30 seconds, 512 MiB aggregate committed memory, two active processes, two inference threads and 64 KiB output. This is a cold offline job, not subtitle latency. Telemetry is artifact evidence plus observed local invocation, not independent attestation of every OS event.

Ignored prediction artifact `build/two-case-oracle-20261108/bundles/032/predictions.json` SHA256: `73a91e88d59fdfa5d5ab8220b711276de72ccd69fa3137772375cf4c3abd95a9`. Numeric scorer report `build/two-case-oracle-20261108/numeric-32.json` SHA256: `493eae13b9585feade6baa8a14ec237a4604aed47c6d33c29c66210501cf2d94`.

## Zero-inference saved-support audit

[Verified saved-output geometry] Before coverage measurement, associate frozen renderer line 0 with selected detected line 0, and line 1 with selected line 1. Independent support envelopes and saved polygons have strict vertical separation in that order; no support-maximizing rematch was used. The existing evaluator's integer sample-center, full-cell, homography and fixed 1e-6 boundary-uncertainty conventions were reused unchanged. All four mask/crop combinations were evaluated.

| Associated line | Support pixels | Center definite inside | Full cell definite inside | Outside / uncertain / invalid |
| --- | ---: | ---: | ---: | ---: |
| 0 | 5,442 | 5,442 | 5,442 | 0 |
| 1 | 3,753 | 3,753 | 3,753 | 0 |
| Total | 9,195 | 9,195 | 9,195 | 0 |

Cross-crop controls place all support pixels definitely outside the other line's crop. Saved crop dimensions are 691x45 and 488x43; transforms, selected order, boxes and raw polygons equal the original retention baseline. The coordinator independently recomputed full-cell inclusion for all 9,195 associated support pixels and rehashed all 35 audit bindings. No new model, OCR, Tesseract or crop generation occurred during this audit. Saved detected crop bytes/hashes do not exist, so pixel replay verification is unavailable. Geometric containment does not establish cubic interpolation or recognizer-resize preservation.

Ignored audit `build/two-case-oracle-20261108/saved-support-audit.json` SHA256: `f8fcaefabb8f6ec3ff4b86f4d275104f1b4c674eb3f4d4c38e6db46e5147609d`; audit script SHA256: `993dcf0a65c9655bd17ba939fef5363de151b58eee6c2071564ed6eeaf9f5346`.

## Interpretation and next candidate

[Inference] Oracle exactness alongside the repeated detected error establishes sensitivity to the crop path on this exposed case. It does not prove clipping, interpolation damage or a general correction. The complete geometric coverage provides no basis for a margin increase. The oracle uses reference-derived line support and cannot be deployed as a detector replacement.

[Astra design direction] Investigate one separate [original-pixel rectangular-crop prototype](text-detector-original-pixel-crop-candidate.md) using the same detector polygons, outward-rounded integer bounds and zero added margin. This changes endpoint sampling, dimensions and background coverage as well as removing crop-stage perspective resampling; it is not a pure interpolation ablation. First preflight its geometry scope against every retained polygon without inference. Preserve the frozen candidate and keep model/decoder/order unchanged. New candidate execution requires a separate source/configuration freeze and predeclared development inventory; no alternatives or output-selected fallback.

Original strict containment stays 0/4 failed; retained learned recognition stays 30/32 exact with two regressions. No fresh validation, recognition improvement, runtime replacement, translation integration or PS5/live evidence follows from this diagnostic.
