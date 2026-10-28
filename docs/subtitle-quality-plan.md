# Subtitle Quality Plan

Status: first experimental infrastructure increment implemented, 2026-10-28; [results and open promotion gates](subtitle-quality-results.md). This is not a game-readiness claim. [ADR 0006](adr/0006-subtitle-admission-and-quality.md) defines the policy change. Architecture routed to Astra, actual runtime model not independently attested. English recognition is upstream of future Turkish translation; translation cannot repair unknown/missing source text reliably.

## Evidence and First Delivery

[Verified baseline] Pinned Tesseract 5.5.3 / fast English: five original visually referenced stills, one exact and three empty results. Three paced intervals: 555 consumed frames, zero stable submissions. See [method and caveats](video-validation.md). [Hypothesis] Background-independent admission and a suitable preparation profile improve coverage; quantify this instead of declaring success.

The first implementation is a bounded opt-in subtitle policy using existing calibrated crops, the existing provider and no new dependency. Deliver sampled admission independent of RGB preview stability, finish-active/latest-pending scheduling, acquisition-based deadlines/freshness, and safe counters. Keep default stable-only semantics intact. This is useful even if no preprocessing variant passes heldout checks. Do not make automatic text localization a prerequisite for eliminating the verified zero-submission failure.

Calibrate a subtitle band containing the full expected single/two-line layout with margins. The original nominal54-pixel (actual mapped55-pixel) band remains the historical baseline, not a universally valid crop; it can truncate a second line. Use one visually selected broader band consistently across the development/heldout comparison and report the geometry separately from preprocessing changes. [Coordinator-reported] Additional holdouts at approximate seeks 90/180/300/420 seconds were selected and manually labelled before recognition; 180 includes two lines. These are references to inspected saved images, not verified source PTS. Preserve the preselection and withhold their OCR outcomes until the development recipe is frozen. If the new band is selected by inspecting holdout geometry, disclose that calibration exposure and reserve later untouched scenes for final generalization evidence.

Recognition preprocessing is a second separable decision within this work: compare unchanged grayscale against a small predeclared set of PSM, inversion, scale or threshold profiles using current local fixtures. Select at most one explicit profile after validation; if no defensible improvement exists, keep baseline and record failures. Do not silently select different profiles for individual expected strings. Full detector/recognizer replacement remains a subsequent measured decision.

The later [temporal presentation increment](temporal-presentation-verification.md) implements bounded provisional/repeated observations, empty/failure rules and TTL. Mechanical tests/replay do not establish semantic completeness, OCR correctness or comparative flicker/event quality. All observations remain experimental; annotated negative/style/event evidence and confirmed translation-input rules are still required before automatic translation.

## Corpus and Metrics

Keep original five cases as immutable regression/development evidence, with local ignored images/references. Freeze extra scene-level holdouts before profile selection. Adjacent frames or near-identical lines from a development scene do not constitute independent holdouts. Include no-text scenes, bright/dark moving backgrounds, outlined/backplated text, single/two-line subtitles, changing/partial lines and short appearances. Record missing strata explicitly; a single supplied game's heldouts cannot support cross-game claims. Freeze splits, profile parameters and normalization in the local manifest; track only sanitized counters and methods.

Manual reference text is transcribed before looking at variant outputs. Mark illegible/uncertain references and exclude them from exact quality scoring with an explicit count, never call them empty. Use normalized line endings and outer whitespace only for primary exact matching; report a separate declared case/spacing-insensitive diagnostic if useful. CER uses Unicode code points; WER uses a fixed documented English whitespace tokenization. Both are Levenshtein substitutions + deletions + insertions divided by reference length, aggregated by total reference units. Do not substitute token overlap for WER. Empty reference cases have no CER/WER denominator; report their false-positive count separately.

| Measure | Required reporting |
| --- | --- |
| Recognition | Exact matches / referenced nonempty cases; corpus CER and WER; each case's errors; empty-on-visible count |
| False positives | Nonempty OCR on annotated no-text samples and episodes / total negatives; distinguish transient provisional display |
| Detection/localization, if present | Annotated-line recall, candidate precision, crop truncation and two-line completeness; explicit matching rule |
| Stream coverage | Reference subtitle events observed at least once / total; exact events / total; missed brief events by duration bucket; sampled/consumed/dropped counts |
| Timing | Sample acquisition to start, provider time and accepted-result/display latency p50/p95/max; expired/replaced/cancelled counts; age at display |
| Freshness | Last-text-clear delay after disappearance, stale display time, partial/full replacement and no-frame expiry |
| Resources | Peak OCR ledger bytes, active/pending count, process timeouts, owner-thread preparation time; declared machine/build/profile |

Paced LibVLC callback time measures local rendered-delivery latency, not exact source PTS or PS5/network latency. Where exact event durations cannot be derived from saved inspected observations, mark event timing unavailable; do not manufacture coverage or percentiles. Report sample count with every distribution. Engine confidence remains unavailable for the current adapter. Never render zero/100% confidence as a substitute.

## Promotion Gates

1. **Infrastructure gate:** all deterministic ownership, budget, fairness, cancellation, identity and freshness tests pass in Debug/Release and capture-OFF. A continuously changing synthetic background with fixed subtitle content produces completed jobs, not only submissions, under a provider slower than sampling. All three regions make progress. Repeated newer sequences cannot starve active recognition.
2. **Local comparison gate:** run original five plus frozen heldouts and annotated negative scenes with identical inputs/settings across variants. A candidate profile must improve heldout exact/error outcomes without increasing empty-on-visible or negative false-positive counts versus baseline; report any regression per case. If corpus size/strata are insufficient, classify as provisional evidence and keep profile opt-in. This is a comparative engineering gate, not a universal accuracy target.
3. **Temporal gate:** controlled single/two-line, A/B/A, partial/full, one-empty/two-empty, failure, no-frame and rapid-change sequences pass; provisional brief lines appear without waiting for consensus, and no stale text exceeds configured TTL. Record expected losses when provider latency exceeds a subtitle's lifetime; the architecture cannot guarantee every brief line with one worker.
4. **Live feasibility gate:** only after the local comparison, explicitly confirmed PS5 target and separately authorized trial, verify TV/controller continuity plus actual subtitle quality. Existing M0 success is retained evidence, not a promise for changed capture/session setups. No readiness declaration until these blockers pass.
5. **Translation gate:** source observations carry identity, acquisition time, validity/expiry and provisional/confirmed status. Translation must reject expired/mismatched input/results and use a bounded cancellation/cache policy. Turkish quality requires its own references and review; OCR exactness alone is insufficient.

No numerical universal accuracy/latency SLA is established. Choose a product target from measured representative event coverage, error costs and latency before claiming readiness. Success on five selected stills or generated fixtures is integration evidence only.

## Required Deterministic Checks

Use fake clock/barriers where practical: incoming samples faster than recognition; pending replacement without active cancellation; expired pending input never launches; late success after reset/configuration/age expiry rejected; monotonic accepted sequences; three-region round-robin progress; allocation failure and transformed-image budget overflow; no retained pipeline crops; shutdown with blocked child I/O; identical confirmed observations refresh only from their acquisition timestamps; failed/empty observations do not extend nonempty lifetime; two-line boundary preservation; no invented merged sentence; no-frame display expiry. Retain compatibility-policy tests from ADR 0005.

## Handoff and Scope

Sol owns implementation and tests; the architect owns this specification and ADR. Coordinator records actual implemented scope, experimental profile selection, test matrix and remaining failures in current-state.md. User media, reference strings and raw recognition logs remain local/ignored. No dependency download/install, live capture, game input, upload, push or automatic translation execution is part of this specification.
