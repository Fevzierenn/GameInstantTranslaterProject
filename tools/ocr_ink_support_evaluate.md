# Saved-output ink-support evaluation

`python tools/ocr_ink_support_evaluate.py --output build/ocr-ink-audit/support-evaluation.json`

The output is create-only beneath the ignored audit directory. This standard-library-only tool performs no inference, subprocess calls, installation, network access, or edits to frozen inputs. It verifies all freeze artifacts and source/tool bindings; stage source/reference/job/configuration hashes; prediction bundle/input association; configuration source hashes and claimed model/control provenance. Hash binding is not independent execution attestation. The saved provider policy establishes that H consumes original **ROI** sample-center coordinates; the evaluator subtracts the frozen full-frame ROI origin exactly once.

Association replays the frozen stage scorer's deterministic maximum-cardinality IoU >= 0.5 matching, including its iteration order; support coverage cannot affect association. The original strict axis-aligned rectangle containment metric remains separate. Saved polygons must map under the saved H to the saved corner convention within 1e-6; H is never repaired. Missing/invalid saved geometry yields unavailable line diagnostics.

Each full-frame binary mask is loaded separately. Centers are `(x,y)` and cell corners `(x +/- 0.5,y +/- 0.5)`. Domains are `[0,width-1] x [0,height-1]` for centers and `[-0.5,width-0.5] x [-0.5,height-0.5]` for cells. Cells additionally require finite, nonzero, same-sign homogeneous denominators at their center and four corners. Double-precision geometry uses a fixed 1e-6 output-pixel uncertainty band. Nominal inclusive inclusion is reported separately; definite-inside requires every signed boundary distance > 1e-6. Any distance < -1e-6 establishes definite-outside; remaining boundary cases are uncertain. Invalid cases are separate from nominal outside. These disjoint classifications sum to the support total.

The primary cohort has four lines. The ten additional frozen support lines lack saved stage predictions and frozen line associations, so their optional diagnostics are unavailable. Retention whole-observation outputs cannot establish line association and are not repurposed. Exact text metrics contain numbers/booleans only, both per case and per associated line; the two-line case's case metrics repeat in its two rows and must not be summed as independent cases.

Neither center nor conservative cell containment proves cubic interpolation contribution or intensity retention. The original rectangle gate stays failed. No crop margin or acceptance promotion follows from these exposed diagnostics. Numeric reports contain no source or recognized text.

Focused verification: `python tests/ocr_ink_support_evaluate_tests.py`.
