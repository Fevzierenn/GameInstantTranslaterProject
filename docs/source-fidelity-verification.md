# Source Fidelity: Component Mask Experiment

Verification: 2026-10-29; closeout: 2026-10-30. Status: implemented and locally verified as an explicit experiment; general quality and translation gates remain open. Architecture is explicitly routed to Astra and implementation/integration/review to Sol; requested/configured routing is not independent runtime model attestation. [Design and future context contract](source-fidelity-plan.md).

## Diagnosis and Change

The unchanged generated Win32 white-backplate fixture is exact on its full grayscale ROI. Historical v2 selects bright counters inside dark letters as text, cropping to one line. The existing two-line180 game regression has both lines inside its selected union; the remaining errors are added marks/characters associated with scenery inside that union. Fixed2x resampling and simple threshold/inversion ablations did not correct it. These observations explain these failures, not every OCR defect.

The candidate is an explicit `glyph_mask_v3` profile. It reuses the existing bounded component/line selection, retaining inverted original grayscale within accepted component pixels and a fixed one-pixel Chebyshev neighborhood, with white elsewhere to remove distant rejected scenery. The neighborhood clips to the independently selected union; it does not expand localization. Bright-majority input or selected crops fall back to the unchanged original grayscale ROI; absence of candidates also falls back and never proves a negative. Raw and v2 remain reproducible. A review found that the first mask could delete tiny punctuation; the revised rule preserves eligible small component membership without letting those components select or expand the union. Exact rules and limitations are in the design.

The first binary mask corrected exposed180 but regressed a previously exact punctuation character in fresh150. Both variants selected the same bounds; aggregate error reduction did not waive this per-case failure. Retaining original foreground grayscale alone still regressed. The final permitted one-pixel neighborhood corrected both examples, including the production renderer's union-clipped behavior. No heldout fixture was opened during these choices. This supports retaining glyph-edge context in these examples, not a universal proof of the recognizer's failure mechanism.

No word replacement, expected-string lookup, context-based source repair, new OCR engine/model, runtime ensemble or extra provider call is added. Context-aware Turkish translation remains a separate, unimplemented stage. Its design requires original whole observations, chronology and provenance, plus independent bilingual checks for omitted/added meaning, negation, names, numbers, conditions and tone.

## Frozen Inputs

Retain the prior13 stills and all11 subsequent natural-video cases as now-exposed development evidence, including the unchanged two-line180 regression and one natural negative. These groups overlap at180 and must not be summed as independent samples. References and images were not edited. Preserve the unchanged Win32 generated UI expected text/rendering. Separate System.Drawing/GDI+ synthetic fixtures were frozen before recognition:8 development cases (6 visible across one/two-line and three styles,2 texture negatives) and4 sealed post-selection cases (3 visible,1 negative). Parent inspected only the development montage before profile freeze. After the retained native comparisons passed, parent released and visually inspected the sealed fixtures before scoring; all were legible/unclipped. No profile tuning followed sealed results. GDI+ fixtures are not the historical Win32 UI fixture, and static texture backgrounds do not prove moving-background/event performance.

User media, images, exact references, manifests and per-case numeric artifacts remain ignored under `build/`. No source PTS, event transcript, live console trial or general accuracy guarantee is available.

## Final Evidence

The final production algorithm SHA256 is `983eaaed51d1f736edbfe6558175199778b7235f19557e7f855ca61739235dca`, recorded in ignored `build/source-fidelity/profile-freeze-v3.json` before sealed release. The coordinator checked recorded source hashes against the compared files. Native Debug/Release helpers passed32-case pixel/geometry parity per worker evidence; prototype boundary pixels are not assumed identical to the final clipped renderer.

| Group | Route | Exact positives | Character edits/reference | Word edits/reference | Negative false positives |
| --- | --- | --- | --- | --- | --- |
| Prior13 natural stills | Raw | 0/13 | 333/429 | 121/82 | No negatives |
| Prior13 natural stills | V2 | 12/13 | 3/429 | 2/82 | No negatives |
| Prior13 natural stills | V3 | 13/13 | 0/429 | 0/82 | No negatives |
| Subsequent11 natural cases | Raw | 2/10 | 408/326 | 140/63 | 0/1 |
| Subsequent11 natural cases | V2 | 9/10 | 3/326 | 2/63 | 0/1 |
| Subsequent11 natural cases | V3 | 10/10 | 0/326 | 0/63 | 0/1 |
| Synthetic development8 | Raw | 3/6 | 81/341 | 17/61 | 1/2 |
| Synthetic development8 | V2 | 3/6 | 173/341 | 33/61 | 1/2 |
| Synthetic development8 | V3 | 3/6 | 81/341 | 17/61 | 1/2 |
| Sealed synthetic4 | Raw | 2/3 | 31/195 | 6/35 | 1/1 |
| Sealed synthetic4 | V2 | 1/3 | 108/195 | 20/35 | 1/1 |
| Sealed synthetic4 | V3 | 2/3 | 31/195 | 6/35 | 1/1 |

There were no provider failures in these comparisons. V3 produced no empty-on-visible results; V2 produced one on the sealed outlined case. The sealed light/dark two-line backplate examples are exact under V3; the outlined text on a bright texture is not exact. The sealed negative still produces two characters under both profiles. Neither fallback nor an engine success proves text presence. Development V3 matches raw aggregate scores; its benefits there are avoiding V2's harmful selections, not outperforming raw recognition on every style. Counts are case evidence, not a general accuracy percentage or event recall.

| Coordinator check | Result |
| --- | --- |
| Debug/Release full native build and CTest | PASS,51/51 each |
| Capture OFF / OCR ON / video ON Debug | PASS,18/18 |
| Capture ON / OCR OFF Debug | PASS,21/21 |
| Focused Python/native-helper tests | PASS,16/16 each with Debug/Release helpers |
| Explicit generated fake-provider UI | PASS,Debug/Release |
| Unchanged generated Win32 actual-engine V3 UI | PASS,Debug/Release; two exact acquisitions, metadata/full-ROI fallback, temporal agreement and no-frame expiry |
| Release integrated scheduler/provider still checks | PASS,180 and150 exact; actual candidate metadata |
| Independent Sol review | No remaining blocking native/CLI correctness finding; general quality gates remain open |

Final builds reported no compiler warnings. Ordinary CTest invokes neither user media nor the installed engine. The shared ledger tests cover original/scratch/output overlap, all allocation stages, provider-retained images across reset and20MiB rejection for both profiles; halo adds no allocation. Profile/original/selected bounds in accepted results are scheduler-authored, including exception paths, and forged provider metadata is overwritten. Video counters distinguish actual successful raw/candidate/full-ROI outcomes; UI labels only the selected profile, without attributing latest metadata to retained text.

The integrated180 check also exposed a diagnostic comparator bug: expected CRLF was compared with provider-normalized LF. The Sol follow-up normalizes expected CRLF/lone CR to LF and outer ASCII whitespace, preserving internal spaces, case and punctuation. Original references were unchanged. The coordinator rebuilt the video target and reran8 parser/help checks in Debug,Release and capture-OFF after this diagnostic-only fix; original CRLF and an equivalent local LF reference both then gave exact180 results. This fixes measurement, not recognition. The full matrix above preceded only this comparator follow-up, with no later core/UI change.

Local evidence: `build/source-fidelity/prior-regressions/{v2-final,v3-halo-final}/metrics.json`, `coordinator-final-old11/metrics.json`, `final-halo-native-dev8/metrics.json`, `sealed-{v2,v3}-final/metrics.json`, `coordinator-integrated-results.json` and labelled `coordinator-ui-observed-summary.json`. Owner-thread preparation time and natural-stream resource peaks were not separately instrumented; no latency/performance guarantee follows from helper or still-job timing.

## Open Gates

The historical two-line180 and unchanged white-backplate failures are corrected under V3 without a retained exact-case regression. Raw/V2 remain unchanged controls. General complete-source recognition is NOT established: synthetic development remains3/6 exact and the sealed set2/3, with false positives on text-free textures. The profile remains opt-in and unpromoted. Its existing scale/component/maximum-two-line assumptions can omit unsupported text. Runtime text-only observations have no calibrated correctness/completeness confidence. Repeated wrong text is still wrong.

Next diagnose unsupported outlined/background cases and compare a stronger text-presence/localization/recognition approach against these frozen regressions; these sealed samples are now exposed and cannot be reused as fresh holdouts. Brief-event recall, natural negative episodes, cross-game/font/resolution coverage and live PS5 feasibility remain unmeasured. Context and Turkish translation are design-only: no provider, scene detector, dialogue store or confirmed-input policy has been implemented. No new dependencies/models, live capture, media upload, game input or push occurred.
