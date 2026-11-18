# Adaptive OCR Diagnostic Result

Date: 2026-11-18. Status: no candidate accepted for native integration. Sol / medium is the configured preference; no extra agent or independent runtime identity attestation. No install, translation API, media decoding or live capture was performed.

Scope correction: the user subsequently required **all visible text inside the selected region**. The subtitle-only wide-ROI negative counts below include real HUD text and are not full-region false-positive rates. They must not justify deleting HUD text or shrinking a selection. See [the full-region comparison](ocr-full-region-result.md).

## Corrected Diagnosis

Visual inspection of the saved 60-71 s crops contradicts the earlier assumption that every noisy bright/dark frame contained an unreadable subtitle. Four frames contain target subtitles (60, 61, 62, 71); eight do not (63-70). Later wide crops include a partial right-side HUD/location label, which is real off-target text, not proof of invented glyphs. Thus nonempty OCR on these negatives includes both background false readings and off-target text. In particular 63-64 are subtitle-negative, not evidence of failed bright-subtitle recognition.

References are assistant visual transcriptions, not user-approved ground truth. The proposed tighter rectangle [600,1028,720,42] is analyst-selected, not evidence of the user's UI selection. It is a diagnostic geometry for this exposed clip only and may miss longer/two-line subtitles elsewhere. The existing wide rectangle is [230,993,1460,77].

## Frozen Comparison

Twelve original saved PPM frames were checked against their manifest hashes. Four positive references total 36 characters / 8 words; eight references are empty for the target subtitle area. Reference/frame/engine/English tessdata hashes were frozen before OCR. All five new candidates use grayscale, fixed 2x Lanczos scaling and Tesseract English PSM 6. Manual local thresholds use a clipped 31-pixel window and contrast 10, with bright/dark polarity tested separately. No per-frame selection, speaker/word repair or post-filtering was used. The Sauvola follow-up was declared after inspecting the first comparison and uses the engine's thresholding_method=2 with other defaults; it is additional exposed development, not held-out confirmation.

| Candidate | Exact positives / 4 | Nonempty subtitle negatives / 8 | Total character edits including negative insertions |
| --- | ---: | ---: | ---: |
| Historical original wide baseline | 2 | 5 | 102 |
| Wide gray, 2x control | 1 | 5 | 123 |
| Proposed tight gray, 2x | 2 | 7 | 80 |
| Tight local bright foreground | 0 | 7 | 108 |
| Tight local dark foreground | 0 | 5 | 130 |
| Tight engine-native Sauvola | 0 | 2 | 26 |

Sauvola reduces negative insertions but damages positive text: 18 character edits on the 36 positive reference characters, one positive empty, zero positives exact. Tight gray reduces positive character edits to seven but increases negative false readings. Neither meets the combined fidelity/negative-rejection requirement. Do not select a winner from the aggregate edit count alone or describe this as improved product accuracy.

There were 60 new sequential OCR calls (48 initial, 12 follow-up), all status ok, all assigned-before-resume and cleanup verified. Maximum individual contained child elapsed times ranged 225-291 ms across profiles; preprocessing and startup are separate. These cold offline calls do not measure live PS5 subtitle delay, stream recall or translation quality. No prospective/held-out validation occurred, and no native code/profile was changed.

## Private Artifacts and Reproduction

- build/ocr-adaptive-20261118/plan.local.json: SHA-256 360a16d74834b6f39c6c6c3b319d363c2c63f539ebafdef00931108f97c313a8
- plan-sauvola.local.json: SHA-256 acab1ee87741978e2b9fa8cc8eaeb65ebfc035c927bb4a227b7ac09d99f18193
- results/results.local.json and results-sauvola/results.local.json retain raw output, metrics and input identities privately. The latter also records the tool hash.
- contact.local.png is the visually inspected crop sheet. Original evidence was not overwritten.

The opt-in tools/ocr_adaptive_probe.py requires the existing Pillow-enabled isolated Python, a frozen private plan and a new output directory beneath ignored build/. It checks hashes, fixes profiles/settings, runs bounded owned Tesseract children, retains raw output privately and prints only aggregate metrics. Use --run --plan BUILD_PLAN --output NEW_BUILD_DIRECTORY. No dependencies are acquired automatically.

Four numerical tests (uniform backgrounds, clipped edge means, polarity and invalid inputs) pass; these verify the preprocessing implementation, not OCR quality. Debug and Release CTest registration and execution passed. Existing worker/translation checks remain separately recorded.

## Next Focus

First establish a larger visually annotated set for the actual user-selected region: positive subtitle events, blanks and off-target HUD text. Measure subtitle presence and complete-source fidelity separately. Compare a bounded text-presence/line-selection approach using existing verified tools before sending automatic OCR to translation. Review prior learned-detector failures before any reuse; no new engine/install is approved by this result. Never suppress names, punctuation or low-confidence real lines merely to improve negative counts. Retain raw observations and expose uncertainty while eligibility remains unproved.
