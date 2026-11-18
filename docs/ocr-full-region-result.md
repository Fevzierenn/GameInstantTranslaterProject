# Full-Region OCR Layout Comparison

Date: 2026-11-18. User requirement: recognize every visible text item inside the selected region, not just subtitles. No candidate is accepted for product use by this comparison. Sol / medium is the configured preference, without independent runtime identity attestation; no additional agent was used.

## Coverage Contract and Prior Correction

All visible text inside a selected rectangle is in scope: dialogue, HUD, locations, names, punctuation, numbers and repeated words. Confidence is diagnostic, not permission to drop a word. Do not replace uncertain text with guessed words or infer text beyond the selected rectangle. Subdivision may help recognition later, but cannot change the region's coverage obligation.

The earlier adaptive diagnostic used subtitle-only references even for the wide ROI. Its negative counts include real HUD text and are not valid full-region false-positive rates. Retain those results as historical subtitle-target diagnostics; do not use them to justify deleting HUD/location labels or shrinking a user's selection.

A boundary-clipped word cannot support an exact full-region transcription without adjudication. Such cases remain explicitly partial/unscored for whole-region accuracy; preserve all OCR output and record visible complete lines separately. Exclusion from exact scoring is not exclusion from the product output or evidence of success.

## Frozen Inputs and Protocol

Eighteen saved frames were visually reviewed, with the entire existing demo ROI [230,993,1460,77] preserved. This is the existing demo rectangle, not a newly confirmed user selection. Twelve frames are from 60-71 s; six additional fixed samples are approximately 76, 84, 92, 100, 108 and 116 s. References are assistant visual annotations, not independently/user-approved ground truth. All are exposed development, not a held-out benchmark.

Thirteen frames have a complete-region reference: nine contain text and four are truly blank throughout the rectangle. Five contain right-boundary partial text, retained without guessing the missing suffix; they do not count as blanks. One also contains a complete subtitle. Ten complete reference lines are scored for supplemental line recall across all eighteen cases. This set does not establish natural multiline or cross-game coverage.

Frozen before OCR: frame/reference bytes, original source manifest hashes, English engine/data hashes, unchanged full ROI and four fixed settings. Compare English PSM6 block vs PSM11 sparse, at native RGB resolution vs 2x Lanczos RGB. No thresholding, central crop, confidence filter, category filter, per-frame routing, word repair or output merging. TSV preserves all emitted words, line identities, boxes, confidence and boundary contact; equal words/lines are not deduplicated. Whole-region metrics flatten line separators consistently; every emitted word contributes to known-reference errors. Supplemental line recall uses ordered non-reusable exact token spans, not fuzzy word replacement.

## Results

| Setting | Exact full known text / 9 | Complete lines / 10 | Nonempty true blanks / 4 | Character edits / 165 reference chars |
| --- | ---: | ---: | ---: | ---: |
| Block, native | 3 | 5 | 2 | 109 |
| Sparse, native | 3 | 5 | 3 | 71 |
| Block, 2x | 4 | 6 | 2 | 113 |
| Sparse, 2x | 4 | 7 | 4 | 92 |

Character edit totals include insertions on true blanks; boundary-partial cases are excluded from whole-region edit denominators. Higher supplemental line recall does not establish completeness: an observation can contain a correct line alongside missing or invented text. None meets the completeness requirement or is promoted to the native default. The sparse setting captures more complete lines in the 2x condition but makes every known blank nonempty.

All 72 bounded local Tesseract calls completed successfully; all reported assignment before resume and verified cleanup. These are offline cold child calls, not gameplay, stream recall, recognition confidence calibration or full-pipeline latency evidence. No original frames, old freezes or native profiles were changed; no network, new install, media decoding, live capture or translation API was used.

Private artifacts: build/ocr-full-region-20261118/plan.local.json (SHA-256 a87c0f07cd227740d033ef8e3f7043ca0a6dba3ccc81ea6fe99a14db98227471), results/results.local.json, reference files and reviewed contact sheets. Results bind the executing tool source hash. Subsequent source hardening rejects inconsistent plan profile/filter policies, bounds input reads and extracts the unchanged aggregate calculation for testing; it did not re-run or re-score these OCR calls.

## Existing Learned Candidate Preflight

Reviewed prior PP-OCRv5 evidence rather than reinstalling/retrying blindly. The fixed-context candidate historically scored 50/51 exact development positives with one regression; the earlier fresh candidate scored 10/12, and cold whole jobs took multiple seconds. Neither establishes current real-time readiness or complete coverage.

Current read-only verification of the old context configuration rejects host_native_identity: the pinned Defender component still exists with matching bytes, while the two inventoried Kaspersky component paths no longer exist. No learned image inference was run and no guard/inventory was silently relaxed. This does not prove a new OCR/model failure, malware or current unknown-module injection; it means the historical runtime provenance cannot currently be reused as-is.

## Implementation and Next Step

The opt-in tools/ocr_full_region_probe.py reads frozen private build/ inputs, checks identities and fixed profile policy, snapshots the selected region, runs bounded local children and stores all words/TSV privately. Public output is numeric aggregate data only. Existing Pillow-enabled Python is reused; --run, --plan and a fresh --output beneath build/ are required. Seven local tests cover low-confidence/edge preservation, punctuation, duplicates, bounds/malformed TSV ordered complete-line scoring and exclusion of partial text from blank/full-reference counts. These are contract tests, not OCR quality evidence.

Next compare full-region detection plus recognition using a separately reviewed current local runtime identity, retaining raw candidates and uncertainty. Reuse installed model bytes and previous failure evidence; do not download a new engine or alter the old freeze. Keep whole-region exactness, omitted lines/words, extra text, true blanks and partial-edge cases separate. A later warm-worker design and real multiline/held-out validation are required before promoting a learned candidate. The product must never claim complete text from a partial or uncertain result.

Validation: seven new full-region tests and four earlier preprocessing numerical tests pass directly. Debug and Release were reconfigured; seven affected offline CTest entries each passed (review, local provider, context, DeepL, persistent, adaptive probe, full-region probe). No native source change or rebuild.

Follow-up: [the restored local-model comparison](ocr-local-candidate-result.md) now improves the same-frame scored result to 9/9 written observations exact, with unresolved partial-edge and live-runtime limits. Old Kaspersky paths were relocated/updated, not established as uninstalled.
