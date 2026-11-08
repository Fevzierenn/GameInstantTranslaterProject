# Two-Case Oracle Preparation Result

Date: 2026-11-08. Status: **pre-execution preparation checkpoint; natural annotation unsupported**. The user resumed the existing diagnostic. Implementation and two independent blind reviews were routed to `gpt-6.1-sol`; the scope ruling was routed to `gpt-6-astra`. Requested/configured routing is not independent runtime model attestation. The user subsequently authorized the synthetic-only amendment; see the [executed diagnostic result](text-detector-synthetic-oracle-result.md). Zero-call statements below describe preparation only.

## Preparation evidence

[Independent blind review summaries] Two fresh-context reviewers inspected the unchanged 1152x141 natural ROI without predictions, detector geometry, reference strings or each other's annotations. Both identified one line and high-confidence support [465,69,684,92), but reported approximately two-pixel uncertainty where faint compression ringing overlaps the textured background. Their conservative half-open envelopes differed: [463,66,687,95) and [463,67,686,94). Complete support was not certified. The coordinator had previously seen detector geometry and was excluded from blind annotation. Reviewer records were transcribed into ignored artifacts without source text.

The natural case, opaque unique index 0, is **unsupported_annotation_ambiguity**. No envelope union, padding adjustment, reannotation or OCR call was used to resolve it. Shared bright support cannot substitute for complete support.

[Verified synthetic preparation] Opaque unique index 32 binds the original fixture, reference and ROI to the previously frozen renderer-support masks. Two unchanged-pixel oracle crops use exactly three original-resolution pixels of padding and frozen renderer line order. Half-open crop bounds are [239,22,911,57) and [341,69,811,98). Both remain inside the ROI with no overlap of the other line's support. The coordinator independently reconstructed both crop byte streams from the original ROI and obtained byte equality.

[Verified freeze] Ignored `build/two-case-oracle-20261108/freeze.json` SHA256 is `bacc830383ab8a67ff687b7fb9ae8628121408ab22c0624b6737411dc228fb35`. All 30 bindings were independently rehashed: annotations, original fixture/reference/ROI, masks/crops, saved predictions/numeric baseline, five provider sources, unchanged configuration and preparation/scoring sources. Configuration remains `a7e061f0ad0b35e9db1d712a313ffd20a100ba6d2fd512a21e96a9d45e81a3ee`, with bound model/dictionary hashes. One synthetic reference-free job is prepared; its prediction artifact is absent. The initial crop generator is a frozen one-shot preparation script with overwrite behavior; **do not rerun it**. Existing crop hashes and create-only freeze artifacts are the evidence, not a claim of safe generator replay.

## Execution boundary and proposed amendment

[Astra scope interpretation, not OCR evidence] Stop before all inference. The original plan requires exactly two serial jobs with one and two oracle crops and review of the complete two-job preparation. The natural case's unsupported outcome prevents that contract from being completed. Its case-specific stop rule does not explicitly amend the two-job execution inventory.

The amendment is **synthetic-only: exactly one job, two oracle crop evaluations**, with the unchanged provider's inseparable one detector evaluation and, if the expected two lines appear, at most two detected learned-crop evaluations and two sequential Tesseract invocations. Unexpected detected count stops comparison; no retry or fallback. Natural-case inference stays zero. The fixed two-thread, two-active-process, 512 MiB aggregate committed-memory, 30-second and 64 KiB result bounds remain. The user explicitly authorized this amendment on 2026-11-08 after reviewing the preparation summary. The frozen artifact itself grants no authorization. This document's preparation evidence and zero-call totals below describe the pre-execution checkpoint; execution results are recorded separately.

After authorization, the prepared command is:

```powershell
python tools/ocr_candidate_backend.py run --bundle build/two-case-oracle-20261108/bundles/032/jobs.json --config build/ocr-candidates/ppocrv5/runs/final-20261031/config.json --output build/two-case-oracle-20261108/bundles/032/predictions.json
python build/two-case-oracle-20261108/score.py 32
```

Reverify all freeze bindings before execution. Preserve failed/unsupported outcomes and full unscored reference denominators. Do not recreate a missing preparation silently. Compare repeated detected outputs to the saved baseline and report disagreement explicitly. Artifacts remain ignored and contain private text; public reporting is numeric only.

## Verification and limits

[Coordinator verification] Existing retention tests passed 15/15, support-evaluator tests 15/15, and the frozen diagnostic scorer's focused fake checks 10/10. The retained preparation inspector revalidated 36 unique cases and two old bundles. Fake checks cover ordering/internal spaces, missing/failed routes, expected counts and failed reference denominators; they establish tooling behavior only. No native files changed, so no native build matrix was rerun.

New inference jobs: **0**. No recognition improvement or cause was established. Original strict containment remains 0/4 failed, retained learned text remains 30/32 exact with two regressions, and the quality gate remains OPEN. No fresh validation, install, live capture, runtime replacement or translation integration occurred.
