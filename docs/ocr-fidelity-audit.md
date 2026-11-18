# Full-Frame OCR Fidelity Audit

Date: 2026-11-18. Status: measured limitations; no challenger accepted and no live
runtime change. User-selected configuration: Sol / medium, one agent; runtime
identity is not independently attested. No installation, download, API request,
PS5 capture or credential access was required.

## Method and Scope

Nine source frames were selected at fixed fractions0/.33/.67 of each of the three
supplied videos, without consulting their OCR predictions. Original frames were
decoded at their recorded frame indices and hashed. Six frames were annotated
for development; three remained uninspected until the variant decision was
frozen. The entire corpus had already been OCR processed: this reserved audit is
not an independent holdout, random sample or full-video accuracy estimate.

Assistant visual transcriptions name18 confidently readable text items, including
subtitles, clothing, tattoos, bottle/world labels, a HUD number, a name and
watermarks. Uncertain marks were recorded, not completed from game knowledge.
Seven images have incomplete references and cannot establish whole-region
exactness. Two images have complete references. No verified natural-negative
reference exists in this set. Full-frame input is retained for every inference;
these are not measurements of the user's narrower live selection.

Known-item matching is one-to-one and geometric, never selected by textual
similarity. A prediction center must fall inside the reference rectangle, with
IoU at least.05; maximum-overlap pairs are assigned first. This is an exposed,
assistant-annotated diagnostic, not independently adjudicated detection recall.
Character/word edit counts preserve case, punctuation, order and multiplicity;
only the existing outer-whitespace/line-ending normalization is used. Unmatched
predictions are retained and shown. They are not silently included in a partial
reference's character denominator or called false positives without reference.
Complete-region exactness compares every raw output line, including extras.

## Observations

| Split | Known items exact | Known items not detected | Character edits / reference | Word edits / reference | Complete regions exact |
| --- | ---: | ---: | ---: | ---: | ---: |
| Development, existing960 | 5/9 | 3/9 | 24/165 | 6/33 | 2/2 |
| Reserved audit, existing960 | 3/9 | 4/9 | 33/153 | 9/29 | Not scored: all3 partial |
| Combined diagnostic | 8/18 | 7/18 | 57/318 | 15/62 | 2/2; other7 partial |

Five of six subtitle observations match exactly; the other misses a comma. This
does not establish general subtitle recall or full-region completeness. The
remaining three matched-but-inexact items differ by a comma, name capitalization,
and a space representing an elevated monetary digit group. The number reference
does not invent an invisible decimal. Case/layout diagnostics do not alter raw
OCR, reduce strict edit counts, repair the value or establish semantic correctness.
Seven confidently readable small/stylized items were not detected. Inference
returned a result for all nine baseline images with verified owned cleanup.

## Challengers Rejected on Development Evidence

The same pinned PP-OCRv5 models, input pixels, candidate bounds, memory containment
and origin checks were retained. Configurations and references were frozen before
their corresponding inference. No score/category filter or spelling repair was
introduced.

| Variant | Known items exact | Character edits | Complete regions exact | Operation errors |
| --- | ---: | ---: | ---: | ---: |
| Existing detector960, unclip1.6 | 5/9 | 24 | 2/2 | 0/6 |
| Detector1280 | 4/9 | 26 | 0/2 | 0/6 |
| Detector1920 | 1/9 | 134 | 0/2 | 3/6 |
| Full frame plus four overlapping tiles | 5/9 | 24 | 0/2 | 0/6 |
| Detector960, unclip2.0 | 5/9 | 45 | 2/2 | 0/6 |

The1920 failures were typed backend errors; memory exhaustion is not established
as their cause. Tiling preserves the full pass and all conflicting output; only
identical raw text with at least80% overlap of the larger box is deduplicated.
It did not recover the missing known items and raised unmatched predictions from1
to17, breaking both complete-region matches. Larger boxes damaged a subtitle.
No challenger met a nonregression condition. The existing960 setting was retained
before the three reserved images were visually annotated and tested. These
settings are not promoted to native live OCR.

An additional installed Tesseract5.5.3 / English-model PSM6 control processed the
same nine full gray frames, with pinned hashes,10 s per-request caps and64 KiB
output bounds. All nine jobs report assignment before resume and verified cleanup.
Neither of the two complete regions matched exactly. Its line grouping differs
from the learned detector, so partial known-item assignment counts are not used
as an engine ranking; all raw lines remain visible separately. This is not native
viewer parity or a comparison on the user's actual selected ROI. It does not
establish the live default's accuracy or justify an automatic engine switch.

## Artifacts, Checks and Next Focus

Private `build/ocr-fidelity-audit-20261118/` contains frozen plans/configurations,
original images, references, raw outputs, separately rescored artifacts, the
executed audit source snapshot, `sonuc.html`, `gelistirme.html` and `kontrol.html`.
Rescoring adds case/layout display diagnostics without changing strict totals or
raw predictions. A9-frame visual comparison is now available in addition to the
earlier6726-sample OCR/translation activity report. Only sanitized engineering
summaries and synthetic tests are tracked.

Eight dependency-free tests cover geometric assignment, one-to-one ownership,
extra lines, partial-reference limits, errors, punctuation, tile coverage,
conflicting/repeated text and nonrepairing case/layout diagnostics. No real model,
media or API is loaded by those tests. No new live latency result is claimed.

The next technical focus is small/stylized text detection and layout fidelity,
with an expanded independently reviewed reference set before selecting a runtime
change. Native translation remains unconnected; this audit is not permission to
claim reliable automatic translation or all-visible-text acceptance.
