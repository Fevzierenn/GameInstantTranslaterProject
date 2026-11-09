# Minifying recognizer preprocessing candidate

Evidence: offline, exposed development comparison. This is not independent confirmation or PS5/runtime evidence.

## Problem and controlled change

The two-pixel context candidate restored complete support on all 32 eligible masked lines, but achieved only 50/51 exact positive observations. One previously exact two-line synthetic observation lost one letter. Saved crops contained all own-line support and no neighboring-line support. The affected line changed from 460x45 to 464x49; its normalized width changed from 490 to 454. This establishes an input difference, not a proven cause of recognition failure.

Inspection of the pinned recognizer showed one OpenCV resize, followed by float32 CHW normalization and right zero padding. A bounded, model-free audit reconstructed 128 old/context tensors and established bitwise equivalence between the default resize and explicit `INTER_LINEAR` for these inputs. There was no second resize or literal source-column truncation.

The new candidate uses `INTER_AREA` only when the actual resized width and height are both no larger than the source and at least one is smaller. All other crops use explicit `INTER_LINEAR`. The rule uses the actual resized width, not padded canvas width. Crop geometry, detector, model, decoder, dimensions, arithmetic order, normalization, padding and observation assembly remain unchanged. No text repair, dictionary adjustment or output mixing is used.

The recognizer subclass overrides only `resize_norm_img`; inherited initialization, model invocation and decoding remain intact. The actual returned tensor supplies the recorded hash, and metadata is consumed once per crop without retaining image arrays. Dependencies are injected after verified environment/origin setup; no installed package is edited.

## Frozen protocol and validation

- Config SHA256: `ad32fac005fe65a841ef907905f459081b6420db82e82fd2f1bfadc7f729c444`, eight source bindings.
- Development freeze SHA256: `dbde8de2b597c3f825e6378a0a03b3620f28542a60efbaac441e3d352c4c966b`, 429 bindings.
- Same 67 exposed inputs: 51 positives, 16 negatives; bundles 59+1+7; 64 detected crops, prospectively classified as 14 AREA and 50 LINEAR. No oracle crops or retry jobs.
- Primary comparison is the context candidate (`d8eef...`, 50/51), with its three saved prediction files bound before execution.
- Gate: 51/51 exact positives, zero false positives on all 16 negatives, no failed jobs, all 32 eligible support lines passing, and all preprocessing contracts passing. The 50 LINEAR tensors must match saved context tensors exactly.
- Per-job limits remain 30 seconds, 512 MiB aggregate committed memory, two processes, two inference threads and 64 KiB output.

Five preprocessing and seven backend tests passed. Independent review checked 26,510 dimension vectors and inherited method identity. A contained six-vector real NumPy/OpenCV fixture passed tensor equality, returned-array hashes, singleton batch equivalence and metadata lifecycle checks without loading models or running OCR. Its first attempt failed because the test path comparison handled Windows separators inconsistently; that failed artifact is preserved. Only test path canonicalization changed before the successful fixture. Actual candidate no-image setup reached phase 25 successfully.

Architecture was routed to Astra; implementation and independent review to Sol. Routing is not independent runtime model attestation. Native sources and CMake were unchanged.

## Result

**FAIL: no recognition improvement.** All 67 jobs completed once without retries or failed jobs. Learned recognition remained 50/51 exact, with 1/2058 character and 1/380 word edit; negative false positives were 0/16. All 67 learned observation arrays were identical to the context baseline, including the remaining letter deletion in retained case 24. There were no new regressions and no fixes. GTA remained 7/7 exact; the exposed former confirmation positives remained 12/12; retained positives remained 31/32. Tesseract remained 25/51 exact.

All 14 AREA tensor hashes changed relative to the corresponding saved LINEAR tensors, proving that the proposed change executed. All 50 LINEAR tensors remained bitwise identical. All 64 preprocessing records passed their declared contract. Detector outputs and selected counts were unchanged. Independent reconstruction verified all 64 crop byte identities, including one boundary-limited crop. All 32 eligible masked lines passed, with 228383/228383 support pixels inside. Geometry and preprocessing passed; the whole-observation and combined development gates failed.

Total bounded Job elapsed time was 386.903597 seconds; individual jobs ranged from 5.193772 to 6.723792 seconds. Peak aggregate committed memory was 157888512 bytes, with at most two simultaneous processes. Assignment, zero exit and cleanup were verified; there were no limit notifications, API errors or observation overflows. These are cold offline jobs, not streaming latency. All 429 frozen bindings were unchanged afterward.

Numeric report SHA256: `20ad062e8ddfca2b89b19209760ed3477875cc3b1240069eab0b8f1b10201289`. The coordinator independently recounted whole-text edits, false positives, exact integer support coverage, crop bytes, preprocessing dimensions/policy and LINEAR tensor preservation. Private artifacts are under ignored `build/minify-candidate-20261109/`; no source text or media is copied into this document.

The interpolation change is insufficient for this observed deletion. This does not establish that resizing in general is irrelevant or identify a model/decoder cause. Do not promote this candidate, sweep interpolation filters, mix outputs, repair words or reuse the exposed set as fresh confirmation.

## Saved decoder contract audit

Astra directed one bounded, zero-inference audit of retained case 24, using the exact first line as a control. Its 42 characters remain exact across all three candidates. The second line changes from 34 to 33 characters in both context and AREA outputs. The deletion is within a run of adjacent identical letters; two equally optimal character alignments exist. No recognized strings are reproduced here.

Saved artifacts contain neither timestep logits nor token paths. Line confidence is not evidence of a particular blank/repeat decision. Inspection found that the pinned CTC decoder collapses adjacent duplicate token IDs and removes blank ID zero; it does not deduplicate characters in the final string. Model and embedded dictionary identities are unchanged. The saved strings survive UTF-8 JSON roundtrips; source inspection of provider return, serialization and scoring found no internal-letter removal. Normalization changes line endings and outer ASCII whitespace only. This audit demonstrates no wrapper/decoder contract defect and cannot establish the causal token path.

The numeric/source-line audit is `build/minify-candidate-20261109/saved-decoder-audit.json`, SHA256 `5ba34ec4a4607421ad4766a0863d9c2f4818fddd3b9999395955ed6690b745d1`. It reused existing crop/tensor lineage without new tensor generation, model imports or inference. Stop this diagnostic branch. The next design task is a concrete proposal for one alternative recognizer while preserving the detector/context crop, full 67-case preservation comparison and prospective independent confirmation. Supply, license, host ABI and resource fit must be specified before any new acquisition or execution scope. No alternative has been installed or evaluated.

## Limits

All 67 inputs are exposed development data, including the previously failed fresh set. The original sealed reserve remains untouched. Success here would require a separately sealed, independent confirmation before any quality promotion. Historical strict containment failures, natural-image geometry without masks, whole-video event recall, live latency, PS5/controller continuity and Turkish translation quality remain separate evidence gaps.

Post-evaluation commit preparation normalized accidental CRCRLF line endings in `tests/ocr_recognizer_preprocess_tests.py` only. Original hash-bound test bytes and before/after hashes are preserved under ignored `build/commit-format-preservation-20261109/`. Historical freeze bindings refer to those original bytes; use the preserved snapshot when auditing that binding. Candidate runtime sources, model outputs and reported results are unchanged; no inference was repeated.
