# Two-Pixel Context Development Comparison

Date: 2026-11-09. Status: **geometry PASS, recognition/preservation FAIL: 50/51 exact with one new regression**. User authorized continuing the [single context candidate](text-detector-margin-candidate.md). Architecture was requested/configured as `gpt-6-astra`; implementation and independent review as `gpt-6.1-sol`. Routing is not independent runtime model attestation. This is development on already exposed data, not fresh confirmation, runtime integration or live PS5 evidence.

## Implementation and source identity

New `tools/ocr_context_crop.py` validates the original polygon, unchanged base bounds and original normalized-width limit first. It then applies fixed two-pixel context on every side, limiting only additional context at the source ROI boundary. The base rectangle is wholly preserved. The existing immutable axis helper copies the resulting original bytes and enforces the final normalized-width limit. The result owns immutable bytes and records original polygon/base bounds, expanded bounds, requested/effective margins, boundary flags, dimensions, exact translation and pixel SHA256. No padding, resampling, overlap rejection, text repair, per-case choice or output-selected fallback is present.

New sibling backend/bootstrap files bind exactly seven sources: themselves, context helper, unchanged axis helper, supervisor, quality helper and probe. Self-hash key, backend import, argv, bootstrap configuration and host-inventory import name the new siblings. Detector/model/dictionary/decoder/order and recognizer preprocessing are unchanged. Both learned recognition and Tesseract receive the same context crop sequentially. The original six axis-candidate sources and older five baseline sources remain unchanged; import paths, origin/native/spawn guards and resource limits were not broadened.

Configuration `build/context-candidate-20261109/config.json` SHA256 `d8eef064e0749044380d5dd2eb0d13189d7ff3aca9a44e9ea17b439d9201a89c`. Coordinator diff against `9b7d…` changes only source identities, bootstrap and crop policy. Original candidate and failed confirmation records remain intact.

## Review, input union and frozen gates

Owner, coordinator and independent reviewer passed nine helper and seven backend behavior tests. These exercise invalid-base rejection, ROI-limited context, byte preservation/ownership, borrowed-buffer release, metadata, original-width acceptance and an independently valid base whose expanded width exceeds the cap. New helper source-origin acceptance and wrong/missing binding rejection are covered. Both old source sets were independently rehashed. Reviewer also checked 981 synthetic rectangles for byte/bounds/metadata invariants, found no blocker, and made no edits or model calls.

Actual new-bootstrap no-image setup reached phase 25: 6.168323 seconds, peak aggregate committed memory 137,273,344 bytes, at most two active processes, assignment/exit zero/cleanup verified, no limit notification. This is setup evidence, not recognition or latency evidence.

The exact ROI byte/dimension plus original-reference-hash union is 67 cases: 51 positives, 16 negatives. It includes 36 retained cases, seven agreed GTA observations and 24 newly exposed confirmation cases. There are 74 retained/stage/GTA/confirmation memberships, not 74 independent inputs. The five unsupported GTA samples remain in their original study's 12-sample denominator without invented references. Worker jobs contain only ROI path/hash/index and empty oracle arrays. Three size-based bundles contain 59, one and seven jobs; saved detector output predicts 64 crops if it repeats.

Geometry cohorts were fixed before predictions: all 18 newly exposed support lines plus all 14 old independently frozen support lines, uniquely bound by original image, reference, ROI and mask identity. No old line was unavailable or duplicated. Coordinator verified the original support freeze `30235e…` and its 32 artifacts/source bindings, not merely the current mask manifest. These are 32 annotated lines; natural images and the generated UI do not acquire invented support masks.

Both cohorts use unique maximum-total-IoU exact rational association and exact integer cell containment after original-byte/bounds/transform verification. Missing/extra or tied associations fail. Geometry is not allowed to choose runtime margins or repair text. Passing requires 51/51 exact positives, text FP0/16, all 67 jobs successful and all 32 eligible support lines covered. The historical strict containment0/4 failure and failed fresh24 stay separate.

Final `build/context-candidate-20261109/development-freeze.json` SHA256 `8bf6d7091f1fabfe6b2891ca6477d0f99dd7ecb4f9a1dd4f9080d3619bacdef4` binds 341 artifacts. Coordinator independently rehashed all bindings, confirmed absent prediction files, checked the exact source/configuration delta, and recorded release before inference. Budget: 67 serial detector jobs, at most 1,072 learned crops and 1,072 sequential Tesseract calls, no oracle/retries; 30 seconds per whole job / 2,010 seconds summed ceilings, two active processes, two inference threads, 512 MiB aggregate Job committed memory and 64 KiB results. Do not change a failed or slow input to meet this budget.

## Result

All 67 jobs completed once. The first 59-job artifact completed before an agent usage interruption; the coordinator verified its complete successful rows and cleanup, confirmed no context-provider process remained, and ran only the unattempted one-job and seven-job bundles. No first-bundle job was repeated. Scoring and the coordinator's independent recount then completed on the original frozen files.

| Route | Exact positives | Character edits / reference chars | Word edits / reference words | Negative false positives |
| --- | ---: | ---: | ---: | ---: |
| Previous zero-margin learned baseline | 49/51 | 2/2058 | 3/380 | 0/16 |
| New two-pixel context learned candidate | **50/51** | **1/2058** | **1/380** | **0/16** |
| New context Tesseract control | 25/51 | 181/2058 | 92/380 | 0/16 |

Both formerly fresh text errors (source cases 3 and 9) became exact. The old retained cohort instead regressed from 32/32 to 31/32: unique retained index24, one letter deleted. GTA remained 7/7, and the now-exposed confirmation cohort became 12/12. No text false positive occurred in the four retained or twelve newly exposed negatives. Tesseract remains a control; no engine switching, merging or text repair was used.

Text preservation compares against the proper zero-margin `9b7d…` outputs, not the earlier perspective provider. Net improvement from 49 to 50 does not erase a new regression or meet the frozen 51/51 condition. **Whole-observation and combined development gates failed.**

Both geometry cohorts passed: old14 **14/14** lines, 82,480/82,480 support pixels; new18 **18/18**, 145,903/145,903 pixels. No declared support pixel was outside any assigned crop. All 32 lines uniquely associated; detector polygons, scores, base boxes and selected order repeated exactly, with no unexpected count. All 64 actual crops independently reconstructed from original bytes, including requested/effective margins, boundary flags, base/expanded bounds and exact translation. Exactly one UI crop had boundary-limited added context; its original bounds and text were preserved. This is measured containment on annotated lines, not invented natural-frame geometry.

All 67 job statuses were successful, with assignment before resume, natural worker exit zero and verified cleanup. No missing observation, limit notification, API error or overflow was reported. Summed Job elapsed 373.3001629s, range 4.985685-11.3769824s; peak aggregate committed memory 156,508,160 bytes; max two active processes. Actual evaluations: 67 detector jobs, 64 learned crops, 64 sequential Tesseract invocations, zero oracle calls/retries. These fresh-process/session timings exclude orchestration pauses and are not streaming latency or an SLA.

All 341 frozen bindings remained unchanged. The coordinator independently reproduced both routes' normalization/Levenshtein metrics, per-source groups, regressions versus the correct baseline, exact rational associations and all raster-cell counts. No new OCR call was used for verification.

## Remaining regression and decision

Saved-output inspection of retained24 shows two source lines: first exact, second 34 reference characters versus 33 observed, one letter deletion. Both lines have full support containment, with zero support from the other line inside either expanded crop. Second-line crop changed from 460x45 (old normalized width490) to 464x49 (new normalized width454). This establishes a recognition-input difference, not a proven resampling/decoder cause. Do not repair the word from context or select the zero-margin output only for this case.

Saved inspection SHA256 `b27a8ec4f2e6ea4c7f9304a50f6b44f88b2022ac38b8fbf7cce93b6a19ca7109`; cross-line/size comparison SHA256 `9c4e50266d44696286343103a463558d977ea08afa459822195ab5ce6c57ee0a`, under ignored `build/context-candidate-20261109/`.

Numeric report SHA256 `e7fc19dd21b4f47930d0105d15e847e3a761bd51e7cc708528e366767b63ddae`. Prediction SHA256 values: `389721f21bc17cb3eb9b486e872f91d3a0763a75671eecc5bc3e21ed26b3a78c`, `3e5fd491e5910f03423d6288e744fb3c338d31fc99509c40535815580a4c8ac8`, `653f2837355f4091463069c5e7107b0cf0ffe30c397d68293590f6e4544b7a5f`. Independent recount is `coordinator-verification.json`, script SHA256 `7f307fdc1a4cd96d15839a09e5fa8e85681295b54069aa157fc2c6eeb5439a43`. Actual text stays ignored/private.

Preserve this candidate and the prior failed fresh result unchanged. Geometry is repaired on the measured cohorts; complete recognition is not. Next is a bounded, predeclared recognition/preprocessing investigation of the saved regression, not another margin sweep, selective fallback or fresh-set retry. Any later candidate must preserve all previously exact observations and receive separate source/configuration freezing and another independent confirmation after development success. No runtime, live PS5 or translation promotion follows.
