# Single alternative recognizer comparison proposal

Status: authorized experiment completed and rejected. English-v4 fixed the retained letter deletion but regressed7 previously exact observations, yielding44/51 exact versus50/51 for context English-v5. Full protocol, setup corrections and independent verification are in [the result](english-v4-recognizer-result.md). No packages installed, new confirmation or integration performed.

## Decision and evidence

Select only `en_PP-OCRv4_rec_mobile.onnx` as an alternative to the existing English PP-OCRv5 mobile recognizer. The current context candidate achieves 50/51 exact positive observations and FP 0/16 on 67 exposed inputs; the single minification-filter experiment produced no improvement. A saved decoder audit demonstrated no wrapper/decoder contract defect. This proposal tests a different recognizer, without claiming that an older model is more accurate.

The [official PaddleOCR model description](https://github.com/PaddlePaddle/PaddleOCR/blob/main/docs/version3.x/module_usage/text_recognition.en.md) explicitly describes English and numeric recognition for the upstream English v4 model. This establishes intended source-language scope, not compatibility or quality of the converted artifact. Actual punctuation, case and dictionary coverage remain gates. Turkish is the translation target, not the source-language selection criterion.

The installed RapidOCR 3.10.0 route selects this artifact for ONNX Runtime. Its local `default_models.yaml` SHA256 is `90e0159dead16c21adbf000014a46043c981ae097f041d92d8b19a52c2f2ed9a`; lines 346-348 bind the URL and hash. Do not replace installed source with mutable remote tag content. A metadata-only query to the [official model-host file API](https://www.modelscope.cn/api/v1/models/RapidAI/RapidOCR/repo/files?Revision=v3.10.0&Root=onnx%2FPP-OCRv4%2Frec&Recursive=false) independently returned matching size/hash and revision `b8ff564a23de421e7144385bfe120fe2bb869932`.

| Field | Selected value |
| --- | --- |
| Artifact | `en_PP-OCRv4_rec_mobile.onnx` |
| Source | `https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.0/onnx/PP-OCRv4/rec/en_PP-OCRv4_rec_mobile.onnx` |
| Expected bytes | 7653044 |
| SHA256 | `e8770c967605983d1570cdf5352041dfb68fa0c21664f49f47b155abd3e0e318` |
| Model metadata API snapshot SHA256 | `36fc06f60ebaf78ed435d45833b8c2df8c24676554d60b3e8ea52f65b8280838` |
| Cached locally | Yes, acquired after authorization; independently verified |
| Host/engine reuse | CPython 3.14.7 AMD64 GIL, RapidOCR 3.10.0, ONNX Runtime CPU 1.31.1 |
| New wheels / conversion / dictionary fallback | None permitted |

Latin v5 mobile was screened from metadata only. The [current official language table](https://www.paddleocr.ai/latest/en/version3.x/algorithm/PP-OCRv5/PP-OCRv5_multi_languages.html) does not list English for its Latin row, so it fails this proposal's documented English-source gate. No Latin model was acquired or evaluated. No additional candidate is authorized by this plan.

## License and acquisition envelope

The exact-tag [model card](https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.0/README.md) declares Apache License 2.0; its refreshed bytes match the retained card SHA256 `3dc91bb3cb667df783178917d69b38bfabb8c935596f34243a1c9f0d36916b6e`. Existing model-host repository metadata also declares Apache License 2.0. This is host-declaration evidence; no separate per-weight license file has been established. Retain declarations/notices; local evaluation only, no redistribution claim.

Observed existing candidate supply: 141436994 cumulative received bytes and 478077720 disk bytes. This proposal fetched only 12645 bytes of metadata/card bodies, stored separately under ignored `build/recognizer-alternative-proposal-20261109/`; HEAD requests read no artifact body. Existing supply allowance is 256 MiB cumulative download and 1 GiB disk. A proposed new maximum of 8 MiB cumulative transfer, including failed attempts and notices, fits that allowance even after these metadata bodies. Recompute disk and cumulative transfer before acquisition; include staging/temporary duplicates. Artifact size alone does not establish inference memory fit.

After authorization, acquire only the selected weight and necessary small notices into a new project-local directory, never overwrite either existing model. Require exact expected size and SHA256 before imports; record receipt/redirects and count failed transfers. No package install, global PATH change, network inference or automatic fallback. A mismatch stops the candidate rather than refreshing the expected hash.

## Implementation and setup gates

Implementation must be routed to Sol and independently reviewed before execution. Create separate v4 candidate backend/bootstrap/config, preserving all existing candidate sources and hashes. Existing code assigns the OCR version jointly to detector and recognizer; the new candidate must explicitly keep detector PPOCRV5 and set recognition PPOCRV4 only. Freeze the new model and its own ordered embedded dictionary/hash; never reuse the English v5 dictionary hash. Share existing context/axis helpers and containment infrastructure without modification.

Preserve d8 context2px crop, original pixels, LINEAR preprocessing, nominal `[3,48,320]`, dimension arithmetic, normalization, padding, width limits, reading order, thresholds and decoder policy. Do not combine recognizer selection with AREA, repair repeated letters, mix outputs or select candidates per text/confidence.

Run the existing contained setup-only path before image jobs. Require explicit local model paths, CPU-only providers, verified native/import origins, embedded character metadata, finite schema, three channels, compatible 48-high dynamic-width input, and CTC output classes matching dictionary plus space/blank conventions. Freeze schema/dictionary evidence separately before preparing image execution. Check required English symbols without changing references; missing coverage, incompatible preprocessing/schema, absent metadata or resource failure stops as unsupported. No dummy inference is needed for setup. Passing setup is not recognition or memory-fit evidence for image execution.

## One frozen comparison and stop criteria

Reuse the exact 67 exposed inputs (51 positives, 16 negatives), reference hashes, bundle ordering and 64 context crops. Bind d8 context predictions as the primary baseline. Freeze new source/config/model/dictionary and all input identities before the one 59+1+7 run. Each selected crop receives one candidate recognition call; no oracle crops, retries, variant sweeps or text-dependent fallback. Reuse saved Tesseract evidence where unchanged rather than treating a repeated baseline as new evidence.

Retain per-job 30 seconds, 512 MiB aggregate committed memory, two processes, two inference threads and 64 KiB result limits. Finite process/native-origin policy and assignment/exit/cleanup checks remain active. Missing/failed jobs are failures, never empty negatives. Do not relax limits to rescue the model.

Pass requires 67/67 successful jobs, **51/51 exact positives with zero character/word edits, FP 0/16**, preservation of every previously exact observation, unchanged detector outputs/selection, all 64 crop identities and all 32 eligible support lines. Coordinator independently recounts full observations, geometry, lineage and resource evidence. Report retained/GTA/exposed-confirmation subgroups and cold offline timings separately. A failure ends this candidate; no second recognizer is implicitly permitted.

A pass supports only proposing newly sealed independent confirmation. The original sealed reserve stays untouched; no exposed set is relabeled fresh. No native/runtime integration, translation, live capture, PS5 interaction, commit, push or publication is included.

## Authorization boundary

The user approved this concrete next step after reviewing the proposed acquisition and comparison scope. Authorization covers the selected weight acquisition within 8 MiB, isolated Sol implementation/review, contained no-image setup, and this single frozen 67-case offline comparison. It authorizes no package installation or live integration. Acquisition is complete: 7653044 received bytes, exact declared hash, no retry. Receipt and root acquisition script are preserved under ignored build directories; the original supply freeze is unchanged.

Routing: focused read-only inventory requested on Luna to reduce cost; architecture decision and revision on Astra. Public routing is not independently attested runtime model identity. Native code/CMake and the existing failed candidates remain unchanged.
