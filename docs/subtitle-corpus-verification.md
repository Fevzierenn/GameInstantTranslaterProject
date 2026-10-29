# Local Subtitle Quality Corpus

Date: 2026-10-29. Status: evaluation tooling, prospective local annotation and paired comparison complete. Implementation is explicitly routed to Sol; requested/configured routing is not independent runtime model attestation. This increment measures the existing recognizer and frozen preparation profile; it does not change recognition, presentation or translation behavior. [Tool usage and schema](../tools/subtitle_quality.md).

## Method

Reference annotation precedes recognition. Keep images, transcripts, manifests and per-case results under ignored `build/quality-corpus/`; track only tooling, generated tests and sanitized aggregate evidence. Record input/reference hashes and exposure labels. Existing exposed cases remain development regressions, not fresh holdouts. New same-video samples do not establish cross-game or cross-style performance.

Ten seeks were predeclared: 5,15,45,75,105,135,195,225,255,285 seconds. The reviewed Release video helper exported validated 1920x1080 BMPs through installed LibVLC; the retired probe was not used. Both the annotator and coordinator inspected the montage. Nine frames contain one visible line; one has no visible text in the fixed ROI, including no overlapping HUD/prompt. Prior artifacts at seek5 required conservative development exposure. The existing two-line180 image/reference was added unchanged as a development regression. Final split: nine prospective cases (eight visible, one negative), two development cases (one single-line, one two-line). No ambiguous references or new two-line examples were found.

Manifest validation caught a singleton-array serialization error before OCR. The initial manifest was preserved; `manifest-v2.json` fixes the schema with unchanged image/reference hashes and a new pre-recognition freeze. Its SHA256 is `1ef72431ee702d559fe383e892fcf0ddaeab3043cf3a6bc62462568a71a03162`. These are still observations at requested seeks, not precise source timestamps or annotated events.

Use identical calibrated input pixels for raw grayscale/PSM6 and the existing native `glyph_union_v2` plus grayscale/PSM6 comparison. A no-candidate preparation result falls back to the full ROI; it is not a negative detector decision. No expected-string selection, automatic profile search or model change is part of this increment.

Primary exact matching normalizes line endings and outer ASCII whitespace only. CER is Unicode-codepoint Levenshtein edits divided by total nonempty reference characters; WER uses whitespace-token Levenshtein edits divided by total reference words. Preserve internal line breaks for exact matching. Report uncertain references as excluded, never as negatives. Annotated no-text cases have no CER/WER denominator; count nonempty outputs separately. Unknown event durations and absent source PTS cannot support short-event recall or timing claims.

## Evidence

The coordinator's first paired run used the frozen manifest, unchanged pinned engine/model and unchanged production preparation source. All22 recognitions completed without provider failures. A subsequent schema-only fix rejects an ambiguous sample incorrectly labelled as a natural negative; the frozen real corpus contains no such case. The coordinator reran all22 recognitions with final source in `build/quality-corpus/run-002/`; aggregate/group results matched the initial run exactly and recorded evaluator/native source hashes matched the final files. Both runs remain ignored local evidence, not44 independent samples.

| Referenced positive group | Raw exact | Prepared exact | Raw character edits/reference | Prepared character edits/reference | Raw word edits/reference | Prepared word edits/reference |
| --- | --- | --- | --- | --- | --- | --- |
| Prospective single-line,8 | 2/8 | 8/8 | 369/224 | 0/224 | 124/44 | 0/44 |
| Development,2 | 0/2 | 1/2 | 39/102 | 3/102 | 16/19 | 2/19 |
| All positives,10 | 2/10 | 9/10 | 408/326 | 3/326 | 140/63 | 2/63 |

The one prospective natural negative produced no nonempty text in either variant (0/1 false positives each). The prepared helper reported10 candidates and1 full-ROI fallback; fallback occurred on the negative. Candidate status is not detection correctness. Raw recognition was empty on1 visible case; prepared was empty on0. Rates above1 are valid when insertions exceed reference length; these are edit rates, not accuracy percentages. The only nonexact prepared case is unchanged exposed180:3 character and2 word edits over73 characters/13 words. All nine one-line examples were exact in prepared mode, but one is previously exposed.

This small paired comparison supports the existing bright-on-dark profile on these stills. It does not repair the known two-line failure or establish a reliable negative detector: only one natural negative was sampled. Other polarities/fonts/resolutions, new multiline examples and event annotations are still missing. Stratum groups overlap and are not additive. No algorithm/model/profile/expected-string tuning occurred.

## Limits

The previous two-line mismatch and prepared white-backplate failure remain known counterexamples. Passing scorer tests proves metric behavior, not recognition quality. Temporal agreement can repeat wrong text. Translation, live PS5 feasibility, general detector replacement and dependency installation remain outside this increment.

## Checks and Next Step

Coordinator final focused tests passed15/15 with the Debug helper and15/15 with Release. Sol worker builds used C++20 with warnings enabled and reported no warnings. Checks cover exact normalization, Unicode edit units, order/repetition/insertions, CER above1, negative/failure/ambiguous separation, scene/image split leakage, frozen-hash mismatches, private console output, top-down/bottom-up BMP conversion and141-row ROI, subprocess timeout/output limits/cancellation, native candidate/full-ROI fallback, malformed/over-budget input and output preservation. These opt-in helper tests never run installed OCR or natural media. Independent Sol read-only review found no blocking issue; its optional schema inconsistency was fixed and regression-tested. Production core/UI/CMake did not change, so the earlier35/35 Debug/Release application checks are retained historical evidence rather than newly rerun results.

Next expand annotated multiline and contrasting-polarity/style cases plus natural negatives before choosing a bounded recognition/preparation change. Keep exposed180 as a regression, retain the unchanged generated polarity counterexample, and reserve prospective scenes before tuning. Short-event recall, temporal false-positive episodes, display freshness and translation eligibility still need separate event references/contracts. No new dependency/model installation or live trial was performed.

Follow-up: [V3 source-fidelity verification](source-fidelity-verification.md) records a later measured preparation change correcting180 and the unchanged Win32 polarity fixture. The V2 evidence above remains historical; outlined/style and negative false-positive gates remain open.
