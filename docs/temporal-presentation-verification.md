# Temporal Subtitle Presentation Verification

Date: 2026-10-28. Status: bounded temporal presentation implemented and verified. User explicitly required Sol implementation; portable core and UI/video integration were assigned to separate gpt-6.1-sol workers, with Astra contract and independent Sol read-only review. Requested/configured routing does not independently attest runtime model identity.

## Behavior and Provenance

`SubtitlePresentation` consumes scheduler-accepted results on the owner thread, configured explicitly with source session, region generation, OCR epoch and up to3 regions. At most one64KiB display string per region plus constant metadata is retained; snapshots own bounded copies. No images/provider objects, token unions or recognition history are retained. Scheduler/engine/preparation algorithms are unchanged.

A fresh whole nonempty result appears immediately as provisional. Two exactly equal normalized strings on distinct increasing acquisitions/sequences within display TTL produce `temporal_agreement`. This describes repeated observations only, not correctness, provider confidence, text completeness or translation eligibility. A/B/A and partial/full strings are separate provisional observations; longer text does not win automatically and strings are never merged.

One accepted empty result retains fresh displayed text without renewing acquisition TTL and interrupts the nonempty streak. Two consecutive accepted empties clear it. A failure interrupts both empty/nonempty streaks, downgrades held agreement to provisional and neither votes empty nor renews TTL. No-frame expiry clears at the displayed acquisition deadline. A matching new observation after expiry starts provisional; matching strings cannot confirm across expired state. Rejected foreign/duplicate/out-of-order/future/malformed observations neither vote nor renew state.

Displayed identity/acquisition/expiry are separate from latest observation identity/status/acquisition. UI labels `İlk okuma` / `İki okumada aynı` and displayed sample age, while preserving raw status separately. Empty state uses neutral `Kaynak metin yok`; an initial empty result cannot falsely claim two empties. `empty_clears` counts an actual nonempty-to-empty clear, not waiting-to-empty. Reset/reconfiguration/fatal/source/session/dimension changes clear presentation and bind a new explicit epoch.

Integration is only in existing opt-in subtitle modes. Default stable/legacy behavior is retained. Translation remains absent, and raw or temporally repeated text is not a confirmed translation input.

## Coordinator Checks

| Final check | Result |
| --- | --- |
| Debug/Release full build and CTest | PASS,35/35 each |
| Capture OFF / OCR ON / video ON Debug | PASS,10/10 |
| Capture ON / OCR OFF Debug | PASS,20/20 |
| Explicit generated fake-provider UI self-test | PASS, Debug/Release |
| Explicit actual-engine generated raw subtitle UI | PASS, Debug/Release; two exact acquisitions, temporal agreement and no-frame TTL |
| Independent read-only review | No remaining blocking finding |

Final builds reported no warnings; Release checks remain active. Ordinary CTest opens no user media/real engine. Portable worker Debug/Release capture/OCR/video-OFF checks additionally passed5/5 each. New deterministic tests cover phases, exact text/UTF-8/64KiB limits, LF retention, A/B/A, partial/full, one/two-empty and failure interruptions, identity/epoch reset, strict acquisition/sequence order, same-time/future/malformed rejection, TTL without frames, consume-time expiry without intervening snapshot, owner affinity and min/max clock saturation.

Generated UI tests exercise actual controls, retained-text provenance, one-empty/failure retention, two-empty clearing and periodic TTL. Real-engine UI uses the unchanged generated white-backplate fixture WITHOUT glyph preparation, checks two separate acquisitions against unchanged multiline expected text, then checks typed expiry and cooperative close. No preprocessing or fixture was tuned to hide the known prepared white-backplate failure.

## Supplied Video Replay

The existing reviewed LibVLC helper replayed requested30-50s and120-140s intervals sequentially in Release, with the unchanged fixed [.20,.75,.60,.13] ROI, glyph_union_v2 and one scheduler. Original source PTS remains absent; timestamps are actual rendered callback acquisition and source is explicitly rescaled1080p. Each child ran hidden with an external watchdog. No raw recognized text, media or reference text was logged/tracked/uploaded.

| Requested interval | Consumed frames | Accepted successful OCR observations | Empty raw results | Provisional observations | Agreement observations | Actual empty clears |
| --- | --- | --- | --- | --- | --- | --- |
| 30-50s | 184 | 62 | 4 | 22 | 36 | 1 |
| 120-140s | 185 | 62 | 5 | 16 | 41 | 1 |

Both replay processes exited0 and drained, with no callback failures/latest-frame replacements or surfaced expired completions. Total124 successful observations include9empty; 77agreement observations can include repeats of the same caption or systematic OCR errors. They are not77 correct/unique subtitle events. Maximum reported accepted acquisition ages480/510ms and maximum sampled gaps181.293/134.438ms are local observations, not PS5/network/end-to-end latency or performance guarantees. Expiration counters were0 during continuous playback; no-frame expiry is separately proven by deterministic/generated checks.

No annotated event-level transcript/negative corpus exists for these replay intervals. This replay proves execution and counter separation, not accuracy, event recall, false-positive reduction or comparative flicker rate. No side-by-side presentation quality benchmark was performed.

## Open Gates and Handoff

[Previous recognition evidence](subtitle-quality-results.md) remains: selected integrated prepared12/13 exact, fresh4/4, but one exposed two-line case retains3char/2word errors and prepared contrasting-polarity UI fails. Repeating the same mistaken text twice does not repair it. Those defects were not retuned or independently remeasured in this increment. Natural negatives, other styles/games, short-event recall, general multiline completeness, live PS5/controller continuity and Turkish translation quality remain open.

Next build annotated negative/two-line/style and short-event references and measure recognition plus temporal event outcomes before promotion or a detector/recognizer replacement decision. A confirmed translation-input contract and translation provider are not implemented. Keep the profile and temporal modes experimental until the quality gates have appropriate evidence. User media/results remain ignored locally at build/temporal-validation/replay-results.json; no new installs/models/decoders, account actions, game input, live capture, media export or push occurred.
