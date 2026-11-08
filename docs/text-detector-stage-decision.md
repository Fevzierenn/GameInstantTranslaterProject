# Exposed Detector Stage Results and Next Diagnostic

Date: 2026-10-31. Status: narrow offline architecture decision; no runtime integration, installation or fresh confirmatory evaluation authorized by this document. Requested model: `gpt-6-astra`; runtime identity is not independently attested.

## Evidence and Interpretation

[Verified local artifact inspection] Frozen configuration `a7e061f0ad0b35e9db1d712a313ffd20a100ba6d2fd512a21e96a9d45e81a3ee` has six completed exposed cases and no failures in `build/ocr-candidates/ppocrv5/runs/final-20261031/coordinator-exposed-numeric-report.json`. Oracle learned recognition and detected-crop learned recognition each yield 3/3 exact positives, zero character edits over 152 reference characters and zero word edits over 26 reference words. The three negatives emit no text or detector candidates. Detected-crop Tesseract yields 0/3 exact positives, 66 character edits and 23 word edits. These are exposed synthetic observations, not general accuracy or fresh validation. The report itself labels adapter provenance as claims rather than execution attestation; process execution evidence remains separately owned by the coordinator.

Four reference lines match four detections at IoU threshold 0.5, with no unmatched detections or missed lines, but strict reference-box containment is 0/4. The existing acceptance gate therefore remains failed. Do not replace its result retrospectively, discard its margins or declare full-source preservation because recognition happened to be exact.

[Verified annotation provenance] `build/detector-probe/stage_probe.py` uses renderer `maximum_measured_line_width` and `maximum_measured_line_height`, shared across every line in a case, plus a fixed three-pixel margin. The renderer obtains these measurements through `System.Drawing.MeasureString`; these are not separately measured per-line visible-ink bounds. `stage-annotations.json` freezes those envelopes.

Numeric axis-aligned comparisons in ROI coordinates explain each failed containment:

| Line | Frozen reference xywh | Detected xywh | Reference envelope outside detection |
| --- | --- | --- | --- |
| Development one-line | 265,38,622,43 | 259,39,631,42 | Top 1 px |
| Development two-line, first | 278,15,596,42 | 344,12,464,48 | Left and right 66 px each |
| Development two-line, second | 278,62,596,42 | 277,61,593,45 | Right 4 px |
| Former holdout one-line | 303,38,546,49 | 299,42,557,47 | Top 4 px |

[Inference] Shared maximum line width can include substantial blank space around a shorter line; font measurement and the fixed margin may also extend beyond actual ink. Thus 0/4 proves failure to contain the declared envelopes, not that four lines lose glyph pixels. Conversely, exact recognized strings do not prove all glyph/outline pixels survived cropping: recognition can recover text from incomplete visual evidence. Neither polygon rectification nor visible-ink containment is established solely by an axis-aligned box comparison.

The learned recognizer succeeds on both diagnostic crop routes here while Tesseract fails on detected crops. This supports proceeding with bounded learned-pair investigation, not a claim that detection alone repaired the source or that the recognizer will preserve retained natural text.

## Next Design: Annotation Audit Before Crop Changes

First define an independent per-line ink/outline-support annotation procedure, without consulting detector boxes, scores or recognized strings. Preserve original image/reference/annotation hashes and all original scores. If the original deterministic renderer can reproduce each image exactly, export each line's foreground support separately using the identical font, positioning, antialiasing and outline operations. Define support and rounding before comparison, including faint antialiasing and outline pixels; verify regenerated composite bytes against the original. Do not use the candidate detector or hand-fit support to its crops. If exact reproduction is unavailable, use separately reviewed manual annotations with an explicit uncertainty record instead of presenting regenerated geometry as ground truth.

Audit all four lines, not only selected errors. Report per-line support coverage through the actual crop/rectification transform, including punctuation and outline, separately from the original rectangle-containment metric. Any revised annotations on these already exposed cases are diagnostic evidence only. A revised future geometry acceptance contract requires an explicit prospective decision, independently annotated fresh data and a freeze before output. The original 0/4 failure remains in the record.

Only if this audit establishes actual support loss should a crop-margin candidate be proposed. Specify one deterministic geometry-only rule across all cases, inverse mapping, image-boundary clipping/unsupported behavior, resource bounds and expected background-admission cost. No per-string margin, output-selected profile, threshold sweep or reference-driven crop adjustment. A crop change creates a new candidate and requires the fresh-validation policy in [freeze clarification](text-detector-freeze-clarification.md). This document selects no margin and authorizes no such implementation.

## Retained Natural Text-Only Regression Diagnostic

Running all retained natural positives through the unchanged frozen end-to-end provider is a legitimate next diagnostic within the already authorized offline comparison. Geometry need not be invented to evaluate text retention:

- Predeclare the full retained case inventory, unchanged source image/ROI/reference hashes and prior exact/nonexact status. Deduplicate overlapping identical image/ROI/reference cases and document membership; do not select only historically successful outputs.
- Prepare reference-free provider jobs with `oracle_images=[]`. Preserve the original ROI and candidate/configuration/model/source hashes. Make no oracle recognition calls and no changes to inference behavior. If the existing frozen provider cannot support this job shape, stop and review rather than silently change it.
- Evaluate the learned detector/recognizer whole-observation output with the existing `subtitle_quality.measure` normalization/CER/WER/exactness semantics. Hash the diagnostic preparation/scoring harness separately. Any other arm already inseparable from the frozen job remains separately labelled; do not imply a new oracle arm or promote an unrequested provider modification to avoid it.
- Mark geometry and oracle metrics **not evaluated: independent annotations unavailable**. An empty oracle list for a positive is absent annotation, not evidence of a negative or zero reference lines. Use a dedicated text-only report; do not route these positives through stage scoring that assumes complete line annotations.
- Report exactness and character/word errors over complete denominators, every timeout/resource/provider failure, missing observations and any regression of a previously exact case. Failure is not empty-text success. Keep references and recognized strings in ignored artifacts; public reports contain aggregate numbers and opaque identifiers.

This diagnostic can falsify retained-text preservation but cannot pass the unresolved geometry or fresh-validation gate. Retained regressions, exposed synthetic scores and later fresh evidence remain separate. Keep the existing two-thread/two-process/512 MiB/30-second/64 KiB limits. No fresh confirmatory run should proceed while the quality-gate interpretation/design remains unresolved.

No runtime replacement or translation-readiness conclusion follows. Natural-video event recall and TV gameplay/PS5 controller continuity remain separate blocking evidence requirements; secondary-account success is setup-specific.
