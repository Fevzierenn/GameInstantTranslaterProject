# Offline detector and recognizer stage probe

This dependency-free scaffold prepares and scores artifacts. It implements no
learned inference and does not change runtime OCR, preprocessing or translation.
Fake artifact tests are not learned-model quality or PS5 evidence.

The comparison separates:

- Detector geometry and negative detections on the same original full ROI.
- Candidate recognizer on independently annotated oracle lines.
- Existing pinned Tesseract on every emitted detector line, with English/PSM6.
- Candidate recognizer on those same detector lines.

The producer must use original integer-grayscale input, a frozen reading order,
and frozen crop/padding/configuration rules. It must emit all candidates and any
filtering counts. Scores are uncalibrated diagnostics. The scorer neither filters
by score nor repairs reading order or words using references. All emitted text,
including unmatched detections, contributes to source-fidelity metrics.

## Prepare jobs

Use the existing `subtitle_quality.py` frozen corpus manifest format. References,
images and every input/output here must resolve under ignored `build/`.
Ambiguous cases require separate adjudication and are rejected by this probe.
Freeze independent line geometry before model comparison, using human annotation
or recorded renderer geometry rather than OCR-selected boxes:

```json
{
  "schema_version": 1,
  "frozen_at": "<UTC timestamp>",
  "manifest_sha256": "<64 lowercase hexadecimal characters>",
  "coordinate_space": "roi_xywh",
  "source": "independent_geometry",
  "cases": [{"id": "<corpus id>", "line_boxes": [[10, 10, 100, 30]]}]
}
```

Boxes contain the complete annotated line including punctuation/outline, are
integer coordinates relative to the corpus ROI, and appear in independent
reading order. A negative has zero boxes. The expected line count must match the
unchanged reference's line count. Do not treat now-exposed corpora as holdouts.

```powershell
python tools/text_detector_probe.py prepare --manifest build/probe/manifest.json --annotations build/probe/annotations.json --output build/probe/jobs
```

This creates original ROI and individual oracle-line PGM images plus `jobs.json`.
The new directory must not already exist. No provider or engine is called.
The bundle contains no references. A future isolated inference adapter consumes
these exact hashes/images and writes its results under `build/`.

## Backend artifact contract

The artifact has `schema_version: 1`, `bundle_sha256` for `jobs.json`, a
`provenance` object, and `cases` in exact job-index order. The provenance requires
64-character lowercase SHA256 strings for `detector_artifact_sha256`,
`recognizer_artifact_sha256`, `adapter_sha256`, `tesseract_engine_sha256`,
`tesseract_model_sha256` and `frozen_config_sha256`. Archive the referenced config,
artifact lock/checksums, runtime/package inventory and license provenance next
to the predictions. The scorer compares the claimed control hashes to the local
pinned engine, but these claims are not model-execution attestation.

Each case contains:

```json
{
  "index": 0,
  "status": "ok",
  "raw_candidate_count": 1,
  "filtered_candidate_count": 0,
  "raw_detected_boxes": [[10, 10, 100, 30]],
  "raw_detector_scores": [0.2],
  "selected_candidate_indices": [0],
  "detected_boxes": [[10, 10, 100, 30]],
  "detector_scores": [0.2],
  "oracle_recognizer": ["<line result>"],
  "detected_tesseract": ["<line result>"],
  "detected_recognizer": ["<line result>"]
}
```

Raw candidates retain backend order, geometry and scores. Unavailable native
scores stay `null` (the whole score array or individual entries); do not invent
confidence values to satisfy the schema. Selected indices give
the frozen reading order of all surviving detections; both geometry and scores
must exactly match those indices. Filter counts are retained, including raw
negative detections later filtered by the adapter. The raw and surviving sets
are limited to 64 lines per case; exceeding a cap is an error, never a correct
negative. Available scores must be finite and between zero and one. Record any backend
postprocessing thresholds/configuration before inference; this tool does not
select them. A polygon adapter must freeze its integer box conversion rule and
retain original polygon artifacts separately.

Each recognition array has one entry per corresponding crop, including empty
results. Each complete joined route is bounded to 16KiB UTF-8 before edit
distance. Joining inserts LF between raw per-line strings and applies outer-only
normalization once; line-boundary whitespace is preserved. The candidate
recognizer runs once per oracle crop and once per detector crop; Tesseract runs
once per detector crop. A failed whole-case job instead emits only its index
and `status`: `timeout`, `resource_limit`, `unsupported`, `cancelled` or
`backend_error`. Never encode execution failure as empty text. Whole-case failure
is conservative: available partial stage outputs are not scored. All jobs remain
in positive/negative case denominators; failure counts, statuses and unscored
reference character/word totals are explicit. Edit counts/reference totals apply
only to successful cases; the tool reports no aggregate CER/WER ratio that could
hide failures. Missing/malformed outputs fail scoring. Neither this
contract nor fake tests prove that a future producer obeyed its declarations.

Oracle recognition is not evaluated on negatives because there is no oracle crop
and no recognizer call. Its negative denominator is zero and false-positive count
is `null`, never a claimed successful negative result. Detected-line routes can
score a successful detector-empty negative as the full pipeline's empty output.

## Score without inference

```powershell
python tools/text_detector_probe.py score --manifest build/probe/manifest.json --annotations build/probe/annotations.json --bundle build/probe/jobs/jobs.json --predictions build/probe/predictions.json --output build/probe/numeric-report.json
python tests/text_detector_probe_tests.py
```

Only the six declared hash keys are allowed in provenance; arbitrary extra text
is rejected. The scorer revalidates corpus, annotations, tool/helper and image hashes. It writes only
numeric geometry/metrics and provenance, prints numeric summaries, and never
prints references, observed strings, paths or backend diagnostics. It preserves
original backend artifacts; changing an artifact requires a new evaluation.

IoU >= 0.5 maximum-cardinality one-to-one matching is a predeclared localization
diagnostic, not completeness. A separate strict containment count requires one
detected box to enclose the complete annotated line. Neither proves glyph quality
or semantic correctness; a huge box can contain a line and still harm OCR. All
recognition routes independently retain case-sensitive complete-source edit
counts, exact positives, negative false positives and empty results. Positive
exact counts never include correct negatives. Still jobs imply no event recall,
runtime feasibility, latency, general accuracy or translation readiness.
