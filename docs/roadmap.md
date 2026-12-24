# Windows PS5 Translation Delivery Roadmap

Updated 2026-11-21. Start with [current state](current-state.md). This is the active backlog for the first supported Windows release. Historical plans and experiment reports remain evidence for their own scope.

## Product requirements

- The player continues playing on the TV with the controller connected to the PS5. The companion uses the intended external chiaki-ng game window for images and presents Turkish text on a separate Windows screen or window. The companion must preserve TV/controller continuity and let the user choose the game window when selection is ambiguous.
- The user draws one replaceable rectangle on the preview. OCR covers the entire selected area, including subtitles, HUD, names, numbers, punctuation and repeated text. Preserve reading order, line boundaries and raw OCR. Keep clipped or ambiguous text observable without inventing missing characters. A successful empty read, a failed read and an expired read are distinct.
- The companion translates English to Turkish with the existing DeepL adapter. Show original OCR and Turkish output separately. Provide a clear translation enable control, source review and explicit translation for corrections or individual observations. For hands-free play, define an explicit opt-in and a source eligibility policy based on freshness and observation state. Keep manually confirmed English distinct from automatically admitted OCR, including when selecting context. Preserve the user-selectable context setting.
- The Turkish result follows the current text and disappears promptly on trustworthy clear, expiry, reselection or source loss. A late reply must never overwrite newer text. OCR and translation stay off the UI thread, pending work stays bounded, and capture, navigation and exit remain responsive during delays or errors.
- The supported setup works from documented Windows prerequisites and a reproducible Release build. Local credentials stay outside Git, command arguments and logs. Send only the eligible English text and allowed English context to DeepL. Report missing credentials, provider errors and exhausted quota in Turkish while keeping OCR usable.
- Keep the C++20 core platform-neutral and the Windows capture bridge private and C17. Reuse existing frame ownership, OCR scheduling, presentation and provider boundaries. Initial delivery covers Windows and the supported external Chiaki setup. Mobile, additional providers, a custom Remote Play client and a separate overlay are outside this first release. Gemini stays disabled.

## Verified progress and gaps

| Area | Evidence available | Open for release |
| --- | --- | --- |
| Capture and gameplay | Historical user-reported 30+ minute TV/controller pass. A separate five-second capture obtained 245 window frames and a 1080p PNG. The single-region viewer has shown a Chiaki preview and English OCR. See [M0](m0-status.md), [M2](m2-verification.md) and [UI verification](ocr-ui-verification.md). | A current trial with OCR and Turkish enabled, recovery and explicit target selection in the supported setup. |
| Region and OCR | The frozen 27-selection saved-video audit found 18/28 judged items exact and 14/15 completely referenced regions exact for both local profiles. Neither emitted text on the four verified blanks. See the [selected-region audit](ocr-region-reference-audit.md). | Six judged items were missed and other items differed. Small/stylized text and layout fidelity remain open. Baseline local OCR is the proposal for further evaluation. The launcher still defaults to Tesseract. |
| Translation | The native viewer displays Turkish beside English. Its generated fixture covers admission and recovery. The 45-second interactive saved-media replay delivered 12 Turkish panel writes. The earlier three-video batch produced 3,498 translated intervals. See [current state](current-state.md) and the [video report](video-ocr-report.md). | Visually accept the viewer, review Turkish meaning, and verify the integrated DeepL game flow on a confirmed target. |
| Performance | In the interactive saved-media run, host-frame-to-control p50 was 2.34 s and p95 was 2.94 s across 12 writes. In the native 18-case corpus, warm OCR p50 was 2.19 s across 72 requests. See [stage measurements](native-latency-measurement.md). | Compare timing with annotated source visibility. Separate worker startup, queue, inference and provider time before deciding what to optimize. |
| Verification and delivery | Full Debug and Release CTest runs passed 107/107 after the replay and startup fixes. See [current state](current-state.md). | Full build and tests of the final release candidate, a clean-user setup trial, a verified supported dependency set and release instructions. |

## Work packages and ownership

The sequencing below lets product integration progress with deterministic fixtures while OCR quality and timing are investigated. A single integrator owns shared CMake registration and final integration. Recheck the current diff and handoffs before taking a file. For simultaneous assignments use separate branches/worktrees or disjoint file ownership. Each handoff should give its package ID, commit/diff, test commands and results, remaining limits and the next dependency. Report test evidence as synthetic, saved video or PS5.

### P0 · Measure and improve native OCR latency · stage measurement complete

**Owner and files.** The latency owner works in the local OCR provider, its streaming child, the fixture CLI and their tests. Coordinate any runtime file overlap with P1.

- The native `--measure` command and baseline measurements landed in `792496e`. Reuse them for comparison.
- Instrument child integrity checks, detection and recognition separately before choosing an optimization. Compare before/after on identical inputs and confirm unchanged text, failure semantics, cleanup and current integrity/deadline behavior. Use the existing model/configuration first.
- Exit evidence consists of a reproducible numeric report with p50/p95/max, hardware, profile, build and run scope. If no safe speedup is found, record where the time goes and carry the measured result into P4. Record pending and failed observations alongside successful latencies.

### P1 · Validate and improve full-region OCR · selected-region audit complete, quality open

**Owner and files.** Start in tools/ocr_fidelity_audit.py, separate offline candidates, tests/ocr_fidelity_audit_tests.py and OCR evidence docs. Keep benchmark media, references and outputs under ignored build/. Coordinate before editing the native provider or its frozen model files.

- Reuse the frozen selected-region set from `887402a`. Both profiles tied on exact items and both upscale candidates regressed. Keep images, coordinates, review rules and baseline results fixed for comparison. Extend coverage with reserved cases where needed, including readable small/stylized labels, numbers, repeated text, blanks, edge cases and short transitions. Add confirmed PS5 captures when available.
- Compare the existing engine/profiles on the same ROI. Audit missed and extra items, exact visible text, character/word edits and formatting, including punctuation, repeated text and numbers. Mark a predicted output over an incompletely annotated area as unjudged where appropriate. Reuse previous negative experiments and preserve all existing baseline data.
- Test targeted detection/layout improvements where the reference shows a miss. Preserve the full selected rectangle and raw output. Avoid guessing clipped text and dropping visible items by category or confidence. During evaluation, record any extra or conflicting OCR output and the resulting latency.
- Exit evidence includes the full-reference comparison, per-case failures and the proposed supported profile. A candidate must improve the priority misses without introducing hidden losses or material regressions. Every known omission on a readable in-scope region remains open for the complete-reading promise. User acceptance applies to the supported game/region profile after P4/P5.

### P2 · Provide the native DeepL scheduler and bridge · implemented and smoke-tested

**Owner and files.** The portable contract is in `include/companion/translation.hpp` and `src/core/translation_scheduler.cpp`. The native Windows adapter is in `src/adapters/windows/deepl_worker_provider.cpp`, with fake-worker coverage in `tests/deepl_worker_provider_tests.cpp`. The `regions_debug` integration belongs to P3.

- The bounded scheduler and warm bridge landed in `4ff4b10`. The real smoke test passed 2/2 synthetic sources, recorded in `d2763ca`.
- Newly accepted requests now publish an empty pending view for the new observation. A matching completion restores Turkish text, including identical output and cache hits. The fake-worker regression checks that an accepted second source immediately drops the first source's text and display metadata.
- Reuse confirmed-source and opt-in automatic admissions. Keep automatically read sources out of confirmed history. Carry the provider fingerprint setup and worker readiness behavior into P3/P6.

### P3 · Connect translation to the viewer and finish recovery UI · visual and live acceptance pending

**Owner and files.** `apps/regions_debug/main.cpp` and its app-owned UI fixtures, plus the launcher seam in `tools/start-live-ocr.ps1`.

- The viewer wiring landed in `1243131`: a TranslationScheduler beside the OCR scheduler with the same session/region-generation binding, separate multiline English/Turkish areas, review-then-confirm submission, an explicit Turkish opt-in for automatic admission (12-byte floor; stale or ineligible sources clear the old Turkish), launch-bound context display, invalidation on reselection/source loss/stop/close, and Turkish typed error copy while OCR stays usable.
- Follow-up fixes separate consecutive confirmations on one observation by advancing `source_revision` per distinct normalized text. Returning to the raw text creates a new revision, identical re-confirmation uses the equivalence path, and rejected submissions retain their rejected status. The generated fixture asserts that A's late reply never appears after B and that a manual source change clears instantly with the late reply discarded.
- Manual source changes are detected against the raw OCR behind the approved translation. The approved edit stays separate. The generated fixture checks that repeated raw OCR neither cancels the pending corrected translation nor clears its displayed result.
- The launcher maps `-TranslationEngine none|simulated|deepl` onto the viewer's five DeepL flags with a config-derived interpreter and context and an offline fingerprint; `-ValidateOnly` checks prerequisites without a window, capture or API call. See [launcher contract](live-translation-launch.md).
- Full CTest passes 101/101 in Debug and Release. Everything to date is generated/synthetic evidence: a live run with the real DeepL bridge requires a user-confirmed Chiaki game target, and live UI observations belong to P5's trial, not to this package's fixtures.

- A failed OCR read preserves a fresh Turkish result until its existing expiry. Confirm during the live trial whether that behavior is preferable to immediate clearing. Rejected submissions receive generic UI copy. P4 needs to separate worker warm-up from steady state. The worker has no readiness handshake.

#### Viewer readability

1. **Implemented.** Use a dark single-region view with labeled English and Turkish panels, fixed preview placement and a visible reselect action. Both panels default to 16 pt Segoe UI and share session-local controls from 12 to 32 pt. Buffer preview painting, hide diagnostic counters from the product view, and keep visible Turkish on fresh equivalent automatic reads.
2. **Visual acceptance.** On Windows at 100%, 125% and 150% scaling, check Turkish letters, multiline wrapping and scrolling at the minimum and maximum text sizes. Check the minimum window size, maximize/restore, and moving the window between monitors. Verify editing, keyboard focus, confirmation and reselecting an area with translation running. Record clipping, unreadable states or focus issues with sanitized generated evidence.
3. **Live acceptance.** Include player readability and convenience in P5. Check that pending, error, recovered and expired states are clear while the player uses the TV and controller.

### P4 · Accept Turkish quality and end-to-end responsiveness · open

**Owner and files.** Own the integrated benchmark, quality references and report. Begin clean-source Turkish review in parallel. Run the measured flow once P2/P3 are integrated and use P0/P1 results to diagnose gaps.

- The viewer now has opt-in, text-free acquisition, OCR poll, translation admission, translation poll and control-write timing with cache and evidence-scope labels. The generated fixture verifies stage order, identity joins and the clock with fake providers. See the [trace contract and reproduction](live-translation-launch.md#viewer-timing).
- Hand-review clean English and Turkish pairs for idioms, negation, intent, names, numbers, game terms, tone and profanity. Include the previously reported failures where a trustworthy source is available. Judge clean-source translation separately from the raw OCR flow. Compare context on/off only on a frozen comparable set when it helps decide the default. Execution success and an HTTP response alone do not establish meaning preservation.
- Measure host acquisition to OCR/translation/display, with startup, queue, OCR, provider and UI delivery separated. Report successful-display p50/p95/max and sample counts, dropped/expired/cancelled work, recognized and translated coverage, slow/short events, and whether Turkish appeared before each evaluated source disappeared. Validate on paced supplied video or an owned source through the same viewer path. Report timing origins accurately; host-local timestamps do not include unmeasured console/network delay.
- The viewer can now play a bounded saved-video segment through the existing libVLC bridge. The first frame waits for a selection and playback starts with **Okumayı başlat**. Decoder callback acquisition time remains separate from media timestamps. The benchmark still needs annotated source visibility, delivery gaps and drops. See the [paced replay evidence rules](video-validation-plan.md).
- Exit evidence is a reviewed Turkish sample set and a repeatable integrated timing report. Use it to agree the responsiveness target and supported setup with the user before claiming live readiness. Material meaning inversions, invented numbers, unresolved stale displays and unexplained missing display intervals are actionable defects. The repository currently has no agreed product-wide p95 target.

### P5 · Pass a current PS5 acceptance trial · awaiting a confirmed game target and acceptance criteria

**Owner.** The user confirms the actual Chiaki game window and reports TV/controller behavior. The integrator owns the trial and evidence. Earlier user-reported M0 footage or timing does not substitute for this trial.

- Play normally on the TV with the controller connected to the PS5 and use the companion on the other Windows screen/window. Run an uninterrupted 30-minute translated gameplay session in the tested setup. Record the build/profile, game and video mode, source and display behavior, sample counts, failures and measured delay. Compare selected-area text including game UI, short lines and transitions against visible source.
- Test interruption/reconnection, resize, reselection and closing separately. Verify no stale frame or translation leaks into the next session and no input interference, stuck worker or persistent capture remains. Record any actual limitations under minimization, sleep, HDR/scaling or network loss rather than inferring support.
- Exit evidence includes user confirmation of unaffected TV/controller play, observed Turkish display throughout the test scope, supported-game quality and responsiveness results, and explicit evidence of recovery. Use the supported profile proposed in P1 and the responsiveness criteria agreed in P4 for the final release trial. Keep user/console/account identifiers and raw dialogue out of tracked reports.

### P6 · Make the supported Windows build reproducible · open, final verification after P5

**Owner and files.** Own release/setup docs and packaging/preflight scripts. Start inventory and prerequisites now. Coordinate shared build and launcher files with the integrator.

- Provide a clear launch and setup path from a clean Windows user/profile. Enumerate supported OS, architecture, Chiaki window/configuration assumptions and pinned dependencies. Replace developer-machine absolute paths in the launch/setup flow with explicit validated configuration or paths derived at setup. Make missing dependencies actionable. Use the existing masked key entry or an equivalent local setup path.
- Document the intended model/runtime supply, notices, version/hash checks, supported defaults, troubleshooting, update/rollback and clean exit. Review redistribution status before including third-party binaries/model weights. Use a bring-your-own dependency workflow for anything whose redistribution has not been established. Release materials should contain an example configuration and no private media, keys, inventories or machine-specific absolute paths.
- Rebuild the integrated commit in Debug and Release. Run both ordinary CTest presets, capture-OFF coverage when portable/core boundaries change, the owned-window opt-in tests and a clean-user Release smoke test. Record the exact commit, config, counts and limitations. Run the supported launch flow and verify required dependencies on the target configuration. Ordinary CTest must stay offline and desktop-free.

## Assignment order and release decision

1. **Make P4 repeatable · delivered.** The offline report separates outcome counts, cache cohorts and nearest-rank timings. Generated tests cover truncated traces, repeated identities, conflicting timestamps and PowerShell log encodings. It reproduces the recorded 45-second trace totals. [Report usage](live-translation-launch.md#viewer-timing)
2. **Measure source visibility · pilot complete.** The first 10 seconds of the selected-region replay have a sampled visual reference and a three-pair clean-English meaning review. Extend annotations to the complete clip and bind source-visible intervals to replay delivery before scoring late or missed control writes. Include all readable content in the selected area. [Pilot evidence](video-validation-plan.md#first-annotated-replay-pilot)
3. **Fix the largest observed loss · two-clip candidate tested.** The separately frozen two-thread variant preserved the original fixture scores and improved recorded delivery on two clips without relaxing origin checks. A padding-only probe recovered the RDR2 title in both variants. Compare that mitigation on independently annotated narrow regions, test release packaging before promoting the verification change, and preserve separate lateness and recovery criteria. [Candidate results](native-latency-measurement.md#separately-frozen-candidate)
4. **Accept the Windows viewer and setup.** Finish P3 scaling and native controls, then verify the P6 Release build on a clean Windows profile. Prepare the same build for the P5 trial on a confirmed Chiaki game target and validate translation, reconnect behavior and TV/controller continuity.

Assignment template for another model:

> Read AGENTS.md, docs/current-state.md and your package in docs/roadmap.md. Implement P[number] within its owned files. Inspect the current diff before editing and coordinate overlaps with the integrator. Use the package's exit evidence as your verification checklist. Report your diff or commit, test commands and results, limitations, and any action required before the next package. Label saved-media, generated and live evidence separately.

The first supported release is ready when the single-region English-to-Turkish workflow, source fidelity, translation quality, freshness, performance, PS5 continuity/recovery and clean setup all pass within the stated support scope. If some readable text is still missed or the integrated PS5 trial is pending, label the build experimental and list the open gates. Public publication, new installations and account/billing changes require their own authorized scope.
