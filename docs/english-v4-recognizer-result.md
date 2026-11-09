# English PP-OCRv4 recognizer comparison

Status: comparison complete; candidate rejected for recognition regressions. This is exposed offline development evidence, not fresh confirmation, PS5 evidence or runtime integration.

## Scope and acquisition

The user approved the [single-alternative plan](alternative-recognizer-comparison.md). Only the recognition model changes from English PP-OCRv5 mobile to English PP-OCRv4 mobile. Detector PPOCRV5, context2px original-pixel crops, LINEAR recognition preprocessing, normalization, reading order, thresholds and decoder policy remain fixed. The failed minification candidate is not combined with this model.

Selected artifact `en_PP-OCRv4_rec_mobile.onnx` was acquired once into ignored `build/ocr-candidates/ppocrv4/models/`. Received bytes: 7653044; SHA256 `e8770c967605983d1570cdf5352041dfb68fa0c21664f49f47b155abd3e0e318`, independently verified against the pinned route and model-host metadata. No new wheel, package installation, graph conversion, global PATH change or model fallback. Original supply/candidate sources remain unchanged. The model-host card declares Apache License 2.0; no separate per-weight license file was established. Local evaluation only.

New backend/bootstrap have a separate seven-source inventory. Saved Tesseract observations are joined only in the parent after frozen baseline hash/provenance and exact detector/selection/crop identity verification. No baseline text enters the image worker. Tesseract values are reused historical evidence, not new baseline calls.

## Setup evidence and correction

The first provisional configuration was never executed. Its successor ran one contained no-image discovery and stopped at phase22 with `QualityError`205, before any image inference. Assignment, exit zero and cleanup passed; elapsed12.268644 seconds, peak135057408 committed bytes, one process, no API/limit notification. Failed artifact SHA256: `bc5e311f8d9844acf0e123877c4335d5c998c7e87e4e5152c7159020d430ac93`.

Independent stdlib-only parsing of the hash-verified ONNX file found float32 input `[dynamic,3,"?",dynamic]` and output `[dynamic,dynamic,97]`. Embedded dictionary has95 unique single-character tokens including a space; SHA256 `5662df9d2d03f0e8ca0d3b0649d6acbab904b6a14b3d3521463c71c37c668ce3`. All56 required exposed-reference symbols are covered. No inference or runtime dependency import was needed for these static checks.

The new wrapper had unnecessarily required literal static height48 and prohibited an embedded space. Astra reviewed the pinned model/decoder contract and ruled that these were overstrict validation conditions. The existing package supplies height48 and appends a space before inserting blank at index0; consequently both space indices must be preserved in the97-class mapping. No deduplication, dictionary replacement or character repair is allowed. A symbolic height is not contradictory static metadata, but does not prove execution fitness at48. Preserve the actual symbolic schema and enforce actual float32 NCHW C3/H48 tensors with unchanged width limits. Failed setup/source snapshots are retained; corrected sources require a new review/freeze before setup and the single image comparison.

The corrected revision passed15/15 stdlib tests plus independent contract fixtures. Its image-only guard checks the already produced contiguous float32 `[1,3,48,W]` feed, width320–1920, records its hash and forwards the same array exactly once. It does not resize or retain arrays. Setup returns before this guard or any image inference. A separate ordered-token/schema check preserves both actual space indices95/96.

Corrected contained discovery passed phase25:8.910304seconds,135282688peak committed bytes,max2processes. Coordinator independently verified actual embedded dictionary,97 ordered decoder tokens, exact symbolic schema, all56 required symbols and all15 discovery bindings. Discovery result SHA256 `3b1acbbe6195ce7a60962697854e055e24eaf573a476b63b46381dffe0aa3bdd`; final recognizer evidence SHA256 `00f52b7aa238b53541495e923dd233c2513e507db679c4fec2f5ae2634ebe068`. No image call was made in discovery.

The separate final configuration disables discovery and binds the actual dictionary/schema. Its contained setup passed phase25:8.014239seconds,136015872peak committed bytes,max2processes. All assignment/zero-exit/cleanup checks passed with no limit/API errors. Setup establishes metadata compatibility, not recognition fitness or latency.

Final config SHA256 `0c77784ae23958cedef56239aab67e10a217e4f55a9e037a457fcce23cb9ef3d`; development freeze SHA256 `d458482d99be8a8aea3782f34ae899d6099c769bfd1732e6260ff6e85d1d6859`,360bindings independently rehashed before release. The exact previous59+1+7 bundles are reused, with64 maximum new recognition calls and zero new Tesseract calls. Actual recognition-input tensor hashes must match the previously audited d8 LINEAR tensors for all64 crops.

## Acceptance

The one comparison uses all67 exposed cases (51 positives,16 negatives),64 detected crops and32 eligible masked support lines. Pass requires51/51 exact positive observations, zero character/word edits, FP0/16, all jobs successful, detector/crop identities preserved, geometry32/32 and containment/resource checks passing. No retries, sweeps, text-dependent output mixing or extra inference probes. Per-job limits stay30seconds/512MiB aggregate committed memory/two processes/two inference threads/64KiB result.

Architecture is routed to Astra, implementation and independent review to Sol. Routing is not independent runtime model attestation. Native/CMake sources are unchanged. Original sealed reserve stays untouched; even a pass requires separately proposed independent confirmation before promotion.

## Measured outcome

**FAIL.** All67 image jobs completed once successfully, with no retry. The English-v4 recognizer fixed the previous single-letter deletion in retained case24, but regressed7 previously exact observations. Overall exact positives fell from50/51 to44/51. Character edits increased from1/2058 to11/2058; word edits increased from1/380 to12/380. Negative false positives remained0/16.

| Exposed subgroup | Context English-v5 baseline | English-v4 candidate |
| --- | --- | --- |
| Retained positives | 31/32 | 29/32 |
| Former confirmation positives | 12/12 | 10/12 |
| Calibrated GTA positives | 7/7 | 5/7 |
| All positives | 50/51 | 44/51 |
| Negative false positives | 0/16 | 0/16 |

Regression indices were retained6/9/33, former-confirmation8/10 and GTA5/7; these are local exposed-case identifiers, not whole-video event indices or recall. The improvement was retained24. No source strings are reproduced. Reused Tesseract remains25/51 exact with181/2058 character and92/380 word edits; this is saved evidence, not a new Tesseract evaluation.

Independent coordinator recount reproduced all text metrics and subgroup results. All64 actual recognition input tensors were bitwise identical to the saved context LINEAR tensors, including shape/dtype; all64 original-pixel crop identities and detector/selection data matched the baseline. All32/32 eligible support lines and228383/228383 support pixels passed; one UI crop had boundary-limited added context. The candidate therefore satisfied geometric/input-preservation checks but failed whole-text quality and the combined acceptance gate. Input equality supports attributing this comparison's difference to the recognition configuration/model change, without identifying the internal causal token path.

Total bounded image Job elapsed time was460.019479seconds, range5.551569–9.530320seconds per job. Peak aggregate committed memory was149995520bytes; maximum simultaneous processes was1 for these image jobs. Assignment, exit0 and cleanup were independently checked; no API/limit/overflow failure. These are cold offline timings, not streaming latency. All360 frozen bindings remained unchanged after execution. No additional model acquisition, tuning, failed-case retry, independent-confirmation run or native integration followed.

Numeric report SHA256: `c84ba0f1586f4ecbe3b32fad33ded58cf95f49ee257944a59c4c979f1ab73370`. Private predictions, telemetry, source snapshots, static audits and independent recount are retained under ignored `build/v4-candidate-20261109/`. Coordinator verification script SHA256: `ab0b6f9ef4e19e27860fbcac13674199ff9929094a090b116bb3914ec6119e02`.

The selected alternative experiment is exhausted. Keep the context English-v5 candidate as the stronger measured development baseline, with its original one-letter defect and open quality gate. Do not combine the v4 correction with v5 outputs or select models using references. No second model, filter sweep or promotion is implicitly authorized by this failed comparison.
