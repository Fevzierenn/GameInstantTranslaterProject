# Selected-Region OCR Reference Audit

Date: 2026-11-18. Status: frozen selected-region reference set compared against
the existing engine profiles; two offline upscale candidates rejected on
regression evidence; nothing promoted and no live runtime change. Model
policy: `opencode-go/glm-5.3` per the 2026-11-18 directive; runtime identity
is not independently attested. No installation, download, network request,
PS5 capture or credential access occurred. All evidence in this document is
saved-video (retained frames and native ROI strips) or synthetic; none is
live. Private per-case text stays under ignored `build/`; only counts and
category-level findings appear here.

## Method and Frozen Rules

The retained material was reused without new capture: the frozen 18-case
native gray ROI corpus (nine written subtitle strips, four verified true
blanks, five boundary-clipped strips), the exposed nine-frame audit images
with their frozen assistant annotations, and the same pinned PP-OCRv5
report harness. The engine-output parity fixtures were deliberately NOT used
as truth: their references are derived from the engine's own output and
would score the engine against itself. Three audit frames with no confidently
readable items (not verified negatives) were excluded by rule; the four native
blanks provide the only verified-negative regions.

Eight user-selection-like rectangles were drawn over the audit frames from the
frozen item boxes only, plus one selection that deliberately cuts through a
subtitle to exercise clipped-item marking (nine frame selections in total).
No prediction was consulted. Images, coordinates, provenance hashes, splits
and review rules were frozen
(`region_reference_rules_v1`, 2026-11-18T21:13:52) before any comparison:
27 cases, 28 judged items, one deliberately clipped unjudged item, five
boundary-clipped unjudged cases, four verified blanks. Development and
reserved scenes stay separate: the reserved slice (four selections, nine
judged items) was scored only after the development comparison.

Frozen review rules: an item is judged only when its reference box lies
fully inside the selection and its text was confidently transcribed. A
straddling item becomes unjudged with a fixed reason; a predicted line over a
partially annotated selection is retained raw and never counted as a hit, a
miss or a false positive. Whole-region exactness is scored only for fully
annotated selections and includes every raw line; a selection containing a
clipped item is downgraded to unscored completeness. Predicted lines over a
verified blank are false positives. Strip references carry no line geometry,
so they freeze center-inside matching; precise boxes keep the IoU-at-least-.05
assignment of the earlier full-frame audit. The first comparison pass used
the IoU floor for the geometry-free strips as well; thin single-line
predictions then scored IoU below .05 against whole-strip reference boxes and
two textually exact predictions were misclassified as misses. That pass was
discarded with both artifacts retained under
`build/ocr-region-references-20261118-discarded-rule-v1/` and the matching
rule was corrected before the recorded comparison. Character and word edit
counts preserve case, punctuation, order and multiplicity; no repair,
category filter or confidence deletion exists anywhere in the path.

## Comparison Over Identical Selections

Both frozen offline report configurations ran over the same 27 selections
with zero operation failures, verified owned cleanup and final integrity in
each run. Warm request wall times are offline measurements on saved pixels
inside an already-ready worker; they exclude worker startup and are not
native-path or PS5-to-display latency.

| Profile | Judged exact / 28 | Missed | Char edits / 491 | Word edits / 95 | Complete regions exact | Blank false-positive lines | Warm p50 / max (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Baseline (detector pixel threshold .3) | 18/28 | 6 | 58 | 16 | 14/15 | 0/4 | 91 / 895 |
| Sensitive (pixel threshold .2) | 18/28 | 6 | 59 | 16 | 14/15 | 0/4 | 87 / 882 |

Per-category denominators are explicit: subtitles 14/15 exact with zero
misses (one long single-line subtitle is detected but inexact; one clipped
subtitle is unjudged), watermarks 3/3, HUD money 1/1 including its digit-group
spacing, name plate 0/1 (case-only difference), tattoos 0/3 (two undetected,
one misread), clothing 0/2 (both undetected), bottle labels 0/2 (one
undetected, one misread), world sign 0/1 (undetected). The sensitive profile
changes nothing on these selections except one additional character edit on
the misread tattoo; its earlier punctuation gain was demonstrated on full
frames, not on these selections. The only inexact complete region is the
long-line subtitle case above; the four verified blanks produced no output
and the five clipped selections stayed unjudged with their raw output
retained (two emit nothing, three emit partial-looking lines that are never
scored as hits or misses). One unmatched single-character line over a
development selection is retained as extra raw output.

## Candidates Rejected on Regression Evidence

The reference misses concentrate in small and stylized world text, so two
targeted, reversible offline candidates changed only the detector input
scale (`limit_type` `min`, never shrinking a selection): upscale to minimum
side 640 and 960, derived read-only from the frozen baseline configuration.
They were evaluated on the nine development-plus-reserved frame selections
(19 judged items, baseline subset 9/19 exact, 6 missed, 58 character edits)
before any wider run.

| Candidate (selection subset) | Judged exact / 19 | Missed | Char edits / 326 | Operation errors | Warm p50 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Upscale to min side 640 | 9/19 | 5 | 69 | 0/9 | 1773 |
| Upscale to min side 960 | 2/19 | 13 | 257 | 4/9 backend | 1051 |

The 640 upscale recovers one clothing label and repairs the long-line
subtitle, but loses every tattoo detection, breaks the exact HUD money item
into a spacing difference, degrades another exact subtitle and misreads the
world sign partially; net exact count is unchanged with more character edits
and roughly twenty times the warm request time. The 960 upscale produces four
typed backend errors on the larger upscaled tensors — the same failure class
as the historical detector-1920 experiment, cause still unestablished — and
collapses both complete regions. Neither candidate meets the non-regression
condition; neither is promoted, no default or launcher file changed, and the
failure artifacts are retained privately. Pixel threshold .2, box threshold
.35, unclip 2.0, detector 1280/1920 and tiling were already rejected in
earlier milestones and were not retried.

## Artifacts, Checks and Remaining Omissions

Private `build/ocr-region-references-20261118/` holds the frozen reference
set, per-case images, raw predictions for every run, durations, comparison
artifacts, candidate subset artifacts, the private Turkish review pages and
the freeze receipt (plan sha256 6cacdff8e202a525, references sha256
0981553dceaa4a71; baseline config b3dd2dfd22c881d6, sensitive config
6238a9b1e65a6a77, candidate configs 66e8b367db290eb1 and 79c1742d7cd6a972;
the elevated monetary digit-group reference stays private). Nothing under
`build/` is committed. The frozen stream configurations and native corpus were
reused read-only and never overwritten.

The extended synthetic suite covers geometric assignment, one-to-one
ownership, unmatched and extra lines, unjudged clipped items and cases,
verified-blank false positives, per-category denominators, offline duration
summaries, frozen-reference validation (completeness/uncertainty/clipping
rules), center-inside strip matching, derivation of selections from frozen
frame annotations, freeze-once refusal and non-mutation of frozen inputs.
Twenty-four tests pass in the already-registered `ocr_fidelity_audit_tests`
CTest entry in both Debug and Release; no CMake registration change is
needed. Tests load no model, media or network.

Open for the complete-reading promise: ten judged items are not exact under
both profiles (six undetected small/stylized labels, one misread tattoo, one
misread bottle label, one name-case difference, one long-line subtitle
inexactness); the repeated bottle-label pair is never read correctly (one
instance undetected, the other misread); two of five clipped selections emit
nothing;
seven of nine frame selections are partially annotated so whole-region
completeness remains unproved for them; no verified negative exists among
the audit frames; short transitions and true two-line wrapped subtitles are
not represented in the retained material; and the harness gray conversion
approximates but does not byte-match the native integer conversion. For
P3/P4/P5: the supported-profile proposal is to keep the existing baseline
local profile as the default with the sensitive profile remaining opt-in —
this audit found no selection-level accuracy difference between them and no
candidate that improves small-label recall without material regressions;
live acceptance remains undecided and must not be claimed from this
saved-video evidence.
