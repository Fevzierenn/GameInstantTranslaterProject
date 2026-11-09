# Newly Sealed Renderer-Controlled Confirmation

Date: 2026-11-09 local time. Status: **FAIL: whole-observation and prospective geometry gates both failed**. Frozen candidate `9b7d2b6856323ed6ae78f2be5efdefba0f74411ee0c039930d65b8ddaef21be6` was unchanged. User-authorized offline continuation included this confirmation after the GTA diagnostic. Architecture was requested/configured as `gpt-6-astra`; independent generation, separate review and evaluation as `gpt-6.1-sol`. Routing is not independent runtime model attestation.

## Independent preparation

A fresh-context generator, separate from the candidate implementer, produced 24 new 1920x1080 images with fixed ROI `[384,810,1152,141]`: 12 outlined positives (six one-line, six two-line; 18 masks) and 12 genuinely text-free negatives. Positives use four already installed regular pixel fonts at 24-34px and balanced bright/dark textures. Negatives use nontext geometric primitives, never text drawing. New strings, seeds, source, font-file identities and raster settings were declared before rendering. Candidate configuration already existed before this generation; the coordinator verified that ordering and the declared candidate hash. The old sealed reserve was not accessed or reused.

Structural preparation failures preceded all model output: an inherited overrestrictive measured-height guard, PowerShell null handling for empty negative references, and schema/seal metadata plumbing. Earlier attempts and metadata versions were preserved. Final generation kept the exact matrix, strings, seeds, fonts, positions and drawing; independent comparison reproduced all 30 existing positive BMP/mask hashes from the preceding attempt. No sample was replaced based on quality results. This is preparation repair, not an OCR retry or tuned crop variant.

Final ignored corpus `build/fresh-confirmation-20261109-v3/` contains 74 sealed members / 236,461,262 bytes. All preparation attempts stayed below 512 MiB. Manifest SHA256 `cc44b8aea6a9ef3ddf4ef6c7f58e28a824e911f265aab33fcb2ae7dd61eb1ab9`; seal SHA256 `ee63d1fedc82de1f90903dcbcf8aeeb163a4d443e7f3b34ae0d027331cdcb0ac`. Generator references, images and source strings remain ignored/private.

A separate reviewer independently reproduced all 24 BMPs and 18 binary masks in memory, matched all 24 literal reference byte streams and four installed font-file hashes, checked masks remain inside the ROI without line overlap, and visually inspected all 24 ROIs. All 18 positive lines were legible/unclipped; all 12 negatives had no visible or intentionally drawn text. Masks replay the same glyph, outline and antialiasing operations with white on black and include every nonzero RGB support pixel. They are declared raster-support evidence, not recovered source alpha. NoFontFallback/family/file identity was checked; glyph-level font-run attestation was unavailable.

Independent QA report `build/fresh-confirmation-review-20261109/numeric-report.json` SHA256 `fa64b3ef1e835dbfe911ff19a66ca36bf378355bc3b689df49bb9edf07271392`. Coordinator verified every corpus member, no full-image/ROI or positive normalized-reference hash collision with exposed development data, 24 distinct provider ROIs and 12 distinct positive references. Generation/reference review did not access candidate predictions. The implementer received the sealed inputs only after independent generation.

## Prospective gates frozen before predictions

The evaluator binds exact source-byte extraction, integer bounds, dimensions and translation matrices. For this translation-only crop, support pixel `(x,y)` is wholly contained exactly when `L <= x < R` and `T <= y < B`: half-open pixel cells lie in the half-open crop raster domain, including the first and last included source pixels. No numerical epsilon or hidden blank margin is needed. A noninteger/nontranslation transform or byte mismatch is unsupported. The generic prior EPS audit is retained as a separately labelled diagnostic and cannot override this exact proof. The historical strict reference-rectangle containment failure 0/4 is not rewritten.

Associate independent tight mask boxes to detected boxes with a unique maximum-total-IoU bijection using exact rational arithmetic; each matched overlap must be positive. Exact total-score ties and missing/extra positive detections fail. No coverage-dependent rematching, output-selected fallback or mask-driven runtime crop selection is allowed.

PASS requires 12/12 exact positive whole observations, no emitted text on all 12 negatives, complete cell containment on all 18 lines and no unsupported/resource failures. Raw negative detector candidates are separately reported; their presence alone is not a text false positive.

Final ignored evaluator freeze `build/fresh-confirmation-evaluator-20261109/evaluation-freeze.json` SHA256 `311b865b71c4c24a85725e123780c4613e4d53d9742b2d88884683d44022608c` binds 112 artifacts. Eleven focused association/boundary/identity/failure tests passed in owner and coordinator sessions. Coordinator verified all bindings and QA before an immutable release record and first prediction. Exactly 24 serial jobs, empty oracle arrays, no retries: 24 detector evaluations, at most 384 learned crops and 384 sequential Tesseract calls, 30s/job / 720s summed ceilings, two active processes, two inference threads, 512 MiB aggregate Job committed memory and 64 KiB result.

## Observed result and independent recount

| Route | Exact positives | Character edits / reference chars | Word edits / reference words | Negative false positives |
| --- | ---: | ---: | ---: | ---: |
| Learned original-pixel rectangle candidate | **10/12** | **2/637** | **3/115** | **0/12** |
| Tesseract control | 0/12 | 77/637 | 51/115 | 0/12 |

All 24 jobs completed successfully, with zero missing observations or unscored references. All 18 detections uniquely associated to their expected lines, with no extra/missing positive lines. Negative raw and selected candidate counts were zero in all 12 negatives. Actual calls were 24 detector evaluations, 18 learned detected crops, 18 sequential Tesseract invocations and zero oracle evaluations. Neither control output nor repeated agreement was used to repair learned text.

Prospective geometry passed **9/12 positive cases and 15/18 lines**. Of 145,903 support pixels, 145,866 were inside and **37 outside**. Fifty-nine exactly-on-boundary cells were mathematically inside; none required an uncertainty allowance. Support failures were opaque case/line 0/0 (20 outside), 3/0 (12 outside), 8/1 (five outside). Learned text errors were cases 3 and 9. Thus correct text can coexist with lost support, and a text error can occur with complete geometric support; clipping cannot explain every failure.

The coordinator independently reimplemented normalization, Levenshtein recounting, exact rational association and integer cell containment, reproducing all aggregates and crop identities. All 18 crop hashes, sizes, bounds and translations matched the original input bytes. All 112 bindings remained unchanged after the single pass.

Summed Job elapsed 135.8602126s; per-job 5.021334-12.8924585s. Peak aggregate committed memory 153,026,560 bytes; max two active processes. All assignments before resume, natural worker exit zero and cleanup were reported with no limit/API/overflow notification. These offline worker/session measurements are not subtitle or end-to-end latency, and artifact telemetry is not independent OS event attestation.

Ignored predictions SHA256 `13b06c4d07ea04c077048bd23b3869d897d68daca38738ccc6710870098c50a3`; numeric report SHA256 `9f68a800880ab8b4048fd4a033a6e0cafee92cb955b8f4042d7fa2610db53f13`. Independent recount is `coordinator-verification.json` beside those artifacts; its script SHA256 `67a6e2826d7282a6c6983c7897d4c452d8c727a3a7ca4907a5eac53b2e0f2cad`.

## Decision

[Astra interpretation] Confirmation failed. Preserve the successful historical 32/32 exposed development and 7/7 calibrated GTA observations as separate evidence, without averaging away this failure. This new set is now exposed development data and cannot be rerun as untouched confirmation. No tuning or recognition retry followed these scores.

Actual support exclusion supplies the prerequisite for investigating one deterministic geometry-only margin candidate, but no margin is chosen by this result. Inspect saved artifacts for directional deficits, ROI/other-line clearance and both edit classes first, with zero new OCR. Any later global symmetric margin must be independent of text/masks at runtime, use original pixels and unchanged detector/model/decoder/order, and be tested against the entire exposed union. Case 9 remains unexplained by support loss. A new candidate requires a new freeze and, after development success, another newly sealed confirmation. No runtime replacement, live PS5/controller trial or translation integration is authorized by this failure.

The subsequent zero-inference inspection and one prospectively specified two-pixel context design are recorded in the [next candidate plan](text-detector-margin-candidate.md). Its 67-case geometry preflight is not recognition evidence and does not alter this failed confirmation.
