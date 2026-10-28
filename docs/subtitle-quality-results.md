# Subtitle Quality Infrastructure: First Increment

Date: 2026-10-28. Status: experimental infrastructure implemented and bounded comparisons complete. User priority is faithful, complete English source text before Turkish translation. API success or nonempty output is not a quality acceptance result. No universal error-free recognition, game readiness or translation readiness is claimed.

## Implemented Scope

Explicit `subtitle_latest_pending` admission samples calibrated regions independently of RGB preview stability. One active provider invocation finishes while newer pending work replaces older pending input; resets/epoch changes still invalidate results. Current-epoch, increasing-sequence results are accepted only within acquisition age. Experimental caller defaults: sample every at least250ms, maximum recognition age1500ms, display TTL1500ms from acquisition. Deadline is clipped to sample freshness. No-frame display expiry is typed `expired`, not an empty success. Actual sample sequence/age is visible while newer work is pending. Missing confidence remains absent.

`glyph_union_v2` is a separate opt-in preparation profile. It localizes bright components on dark surroundings at the tested1080p scale, groups up to2 adjacent centered lines, and sends the original grayscale pixels inside their union to unchanged English/PSM6 recognition. It neither rewrites source words nor picks a recipe from expected text. No candidate means uncertainty/full-ROI fallback, not proof of a blank subtitle. Original ROI and selected prepared bounds are retained separately. Every original/output grayscale buffer and visited/index/4096-component workspace reservation counts against the existing20MiB ledger, including temporary overlap and retained images across reset.

UI flags: `--ocr-subtitle-mode` and optional `--ocr-subtitle-prepare`, with both explicit engine paths. Video tool: `--subtitle-mode`, optional `--prepare-subtitles`; still baseline also accepts preparation without changing admission policy. Defaults retain the prior stable-region/baseline behavior. These are explicit experimental observations; temporal consensus, partial-line retention and the one-empty/two-empty policy are NOT implemented in this increment. Current raw empty/failure presentation behavior remains; automatic translation is not connected.

## Controlled Recognition Evidence

User media/references/results remain ignored and local. The original five manual references were preserved. The nominal old54px ROI actually maps to55px in Regions::map due end-edge ceil; the corrected reproduction matched all five original byte counts. Geometry was corrected before interpreting experiments.

| Fixed recipe over original5, same actual55px input band | Exact | Empty | Character edits/reference | Word edits/reference |
| --- | --- | --- | --- | --- |
| Raw gray PSM6 | 1/5 | 3/5 | 60/131 | 15/28 |
| Raw gray PSM7 | 0/5 | 3/5 | 64/131 | 18/28 |
| Raw gray PSM11 | 0/5 | 2/5 | 63/131 | 20/28 |
| Objective tight gray PSM6 | 5/5 | 0/5 | 0/131 | 0/28 |

Raw inversion did not repair the original failures. Inversion, borders, scaling and thresholding after localization gave no quality gain on those5; unchanged grayscale/PSM6 was retained. This identifies background/localization as a sufficient cause in these samples, not a universal cause.

The first frozen one-line profile improved the initial4 heldouts from raw1/4 to3/4 exact (CER7/154, WER2/29). Visual inspection showed the remaining two-line reference extended below the old band. A prospective wider band [.20,.75,.60,.13], mapped[384,810,1152,141], preserved both lines. The old grouper then chose only one centered line. A fixed two-line union corrected that omission; across the now-exposed9 cases it produced8/9 exact with3 character/2 word edits remaining in case180. Inversion still offered no improvement. Calibration exposure and this second development round are explicit; those9 are not the final untouched validation set.

Profile v2 was frozen at2026-10-28T15:46:11.403Z before new150/210/330/450 image/reference contents were read by the selector. Those4 gave4/4 exact,0 empty,CER0/144,WER0/25. All4 are one-line, same-video/style examples; there are no natural no-text negatives. Standalone native Debug/Release helpers matched prepared bounds and bytes and repeated4/4 recognition. Five synthetic helper bounds/workspace checks passed per build. Ablation phase used118 bounded engine calls; safe counters and frozen-script hashes stay in `build/subtitle-quality/`.

Coordinator integrated Release runner then compared raw and prepared processing on the SAME broad input for all13 inspected stills: raw0/13 exact, prepared12/13 exact. Fresh4 remained4/4; case180 remained nonexact. This is a paired selected-corpus result, not92% general accuracy. Primary matching preserves case, punctuation and internal line breaks; only line endings and outer ASCII whitespace are normalized. Ablation CER/WER use true Unicode-codepoint/whitespace-token Levenshtein edits including insertions; the video tool's token-overlap diagnostic is not WER.

## Paced Admission Evidence

One20s admission-only run used the original narrow ROI and no preparation:61 submitted samples,60 successful accepted observations (12empty), maximum reported acquisition age714ms. This restores progress where the older RGB-gated run submitted0, without attributing the change to preparation.

| Prepared subtitle run, requested source seek | Consumed frames | Submitted samples | Accepted successful observations (including empty) | Empty | Max accepted age ms |
| --- | --- | --- | --- | --- | --- |
| 30-50s | 183 | 61 | 59 | 4 | 740 |
| 120-140s | 183 | 61 | 61 | 6 | 571 |
| 240-260s | 182 | 61 | 61 | 2 | 569 |

All runs used actual LibVLC callback clock, absent source PTS, fixed requested1080p rendering and a single OCR scheduler. All ended/drained, with no callback failures or latest-frame replacements. Prepared total181 accepted observations includes12empty; these are jobs, not181 correct subtitle events. Pending replacement and surfaced expiry counters are not exhaustive loss accounting. Event recall, false-positive rate, brief-subtitle coverage and transcript correctness over these intervals were not annotated/measured. Ages are local acquisition-to-accepted observations, not PS5/end-to-end latency; no percentiles or performance SLA are established.

## UI Counterexample and Build Evidence

Coordinator actual-engine generated subtitle UI checks WITHOUT preparation passed in Debug/Release, including exact multiline control text, real acquisition TTL and no-frame expiry. The optional bright-on-dark prepared mode FAILED the unchanged white-backplate/black-text generated UI expected-text check in a worker Debug run. Admission and provider success were reached; TTL assertion was not reached after the text mismatch. This explicit counterexample was not hidden, tuned away or converted to a pass. It prevents treating this classical profile as a general detector/recognizer and is why it remains opt-in.

Coordinator Debug/Release builds passed after adding the new expired status name; final rebuilds reported no warnings. Full CTest passed34/34 each, capture-OFF/OCR-ON/video-ON9/9 and capture-only19/19. Explicit fake-provider UI checks passed both builds, including moving backgrounds, finish-active/latest-pending acceptance and no-frame TTL. A subsequent test-command-only branch enabled the real subtitle UI check; UI targets rebuilt and all17 relevant CLI tests passed again per build. Ordinary CTest never opens user media or the real engine.

Independent read-only Sol review found no remaining blocking code finding. Saturating time arithmetic and min/max fake-clock tests fixed malformed-time overflow; atomic has_work covers active, pending and posted mailbox to prevent premature drain. New tests cover fairness, deadlines/expiry, provider-retained prepared images, all3 preparation allocation-failure stages and aggregate memory peaks. Architecture was explicitly Astra; implementation/ablation/review Sol. Routing does not independently attest runtime model identity.

## Promotion Status

Infrastructure gate: implemented/tested within this scope. Recognition comparison: promising but provisional and style-specific. Full local quality gate remains OPEN: two-line residual, contrasting-polarity failure, natural negatives, other fonts/games/resolutions and temporal event annotations are missing. Temporal consensus/partial-empty policy remains OPEN. Live PS5 and translation gates remain OPEN. No new engine/model download, installation, media upload, live capture or game input occurred.

Next prioritize temporal presentation plus annotated negative/two-line/style comparisons and, if needed, a measured detector/recognizer alternative against this corpus. Never treat a confidence-free single observation or this profile's successful return as confirmed translation input. The goal remains accurate Turkish translation backed by faithful source acquisition, not merely frequent OCR callbacks.

Follow-up: [temporal presentation verification](temporal-presentation-verification.md) records the subsequently implemented mechanics. The first-increment recognition limitations above remain unchanged; temporal agreement is not correctness or translation eligibility.
