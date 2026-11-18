# Restored Local OCR Comparison

Date: 2026-11-18. Status: observed recognition improvement on exposed saved frames; not integrated into the native viewer and not accepted as complete live OCR. Configured preference: Sol / medium; one agent, runtime identity not independently attested. No install, download, API, new media decode or PS5 capture was required.

## Runtime Recovery

The old runtime freeze referenced two Kaspersky component paths that no longer exist. An isolated load with a separate Defender-only candidate revealed the same two named Kaspersky components loaded from current paths with updated bytes. They were relocated/updated, not established as uninstalled. Current Authenticode status, publisher subject/issuer and company were checked against the earlier reviewed identities; current file bytes, versions and certificate metadata were then frozen separately. Defender bytes still match. No security configuration or service was changed.

New sibling local backend/bootstrap files retain the existing PP-OCRv5 detector, English recognizer, exact two-pixel original-pixel context crop, ordering, no wrapper-score filtering, source/native origin checks and launch restrictions. Schema 4 binds exactly the same three named host components with current paths/hashes; no fourth name, wildcard or directory trust is admitted. Original context backend/bootstrap and all earlier freezes/results remain unchanged. The initial narrower candidate's phase-14 failure is retained privately. The revalidated candidate reached setup phase 25 with worker status ok and verified cleanup.

## Same-Frame Accuracy

Reused the frozen full-region study's eighteen original frames and reference identities. Full ROI [230,993,1460,77] is preserved; the model detects line crops inside it without a central ROI reduction. The native integer gray conversion is applied once: (77R + 150G + 29B + 128) >> 8. No guessed words, category filtering, repair, selective fallback or per-frame output selection.

Thirteen cases have a complete reference: nine written observations and four true blanks. Five additional cases have boundary-clipped text and remain explicitly unscored for whole-region exactness. Ten complete lines can be checked supplementally across the full set. These are exposed, assistant-annotated development inputs, not an independent holdout or user-approved full-game benchmark. Existing direct Tesseract controls use RGB input; the within-crop control and learned recognition receive exactly the same detected original-gray crops.

| Pipeline | Exact known written observations / 9 | Nonempty true blanks / 4 | Complete lines / 10 | Character edits / 165 reference chars |
| --- | ---: | ---: | ---: | ---: |
| Previous direct Tesseract, block/native | 3 | 2 | 5 | 109 |
| Previous best direct Tesseract exactness, block/2x | 4 | 2 | 6 | 113 |
| New detector + Tesseract on its line crops | 7 | 0 | 8 | 7 |
| New detector + learned English recognition | 9 | 0 | 10 | 0 |

All eighteen cold worker jobs completed successfully with assignment before resume and verified cleanup. Learned recognition has zero character/word edits on the scored 165 characters / 31 words. This is promising source-fidelity evidence, not universal accuracy. Two of the five boundary-partial cases emitted no candidate; all-visible-region completeness remains open. Do not hide those cases or claim 18/18 full-region correctness.

## Speed and Warm Prototype

Cold whole-job duration: median 5.937 s, range 5.434-6.590 s. Median detector compute is about 31 ms; all crop stages about 180 ms, including the sequential Tesseract control. The rest includes startup, imports, verification, model loading and teardown. Compute timing alone is not a live latency measurement.

A separate warm sibling caches the exact loaded detector/recognizer and their input wrapper within one owned process; unchanged input/configuration and origin checks remain active. It is a bounded offline batch, not a persistent live service. First implementation returned backend_error due to an incomplete cached component tuple; archived before correction. The corrected all-eighteen batch exceeded its unchanged 30 s whole-Job deadline and was terminated with verified cleanup. These failed attempts are not included as successful latency samples.

Before further execution, the same fixed eighteen inputs were partitioned deterministically into three consecutive six-case batches, with the same per-Job 30 s cap. All three completed with cleanup verified. Across the fifteen requests after their batch's first load: median 1.499 s, range 1.298-2.144 s. First-request median is 5.265 s. Warm text and geometry match cold results on all 18/18 inputs. Cold/warm output parity is separate from recognition correctness.

The measured warm request includes verification and control stages; it is not PS5-to-display delay. About 1.5 s per observation is still material for short subtitles. Startup, a streaming request protocol, cancellation/session invalidation, latest-only delivery and user-region edge handling must be addressed before native integration. Do not reduce origin checks or raise deadlines silently to advertise a lower number.

## Private Evidence

Under ignored build/ocr-local-20261118/:

- config-v2.json: aebb054e28a70bcdd16bece3257357bf37ef83ae41f00a126ab954d10d081645
- bundle/jobs.json: 25f0773a06a9e0bad38ebfeccf47e1190538ba5484949ee24608d83b6aa065cf
- warm-config-v2.json: f19b651691532fbed3675829c828d1239b4639184b9e7a746de19ad1840991e8
- setup-v2.local.json, predictions.local.json, comparison.local.json retain actual setup/outputs and scoring.
- warm-result.local.json and warm-result-v2.local.json preserve failed batch attempts.
- warm-part-{0,1,2}.local.json, bundle/warm-part-{0,1,2}.json and warm-summary.local.json preserve successful partitioned batches and parity/timing.
- Earlier candidate source snapshots and host inventories remain private and unchanged.

Public engineering output contains numeric summaries only. Raw recognition, references and system-specific inventory details remain private. No credentials or Chiaki settings were read.

## Checks and Next Step

Local candidate binding/host-policy tests: 10 pass. Warm binding/batch tests: 13 pass. Existing context-crop tests: 9 pass. Three affected offline CTest entries pass in both Debug and Release after reconfiguration (local, warm, full-region); no native source change/rebuild in this increment. Tests cover exact source sets, immutable original crops, bounded jobs/deadlines, signature metadata and rejection of changed/unreviewed components. They do not prove game accuracy independently of the actual comparison.

The running native OCR viewer still uses Tesseract. Next implement and validate a bounded warm runtime adapter for the single selected region, retaining every detected line and exposing partial/missed text uncertainty. Keep the candidate opt-in until broader multiline/edge/negative validation and measured live timing pass. Then repeat the user's live Chiaki scene before enabling confirmed-source Turkish translation.

Follow-up: [the opt-in native streaming adapter](local-ocr-runtime.md) now exists and passed saved-frame native fixtures. Live acceptance remains pending; the default launcher still uses Tesseract unless local is explicitly selected.
