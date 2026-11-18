# Windows PS5 Translation Delivery Roadmap

Updated 2026-11-18. Start with [current state](current-state.md). This is the active backlog for the first supported Windows release. Historical plans and experiment reports remain evidence for their own scope. The user assigns the work packages below.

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
| Region and OCR | Single selection, bounded scheduling, expiry and experimental local OCR exist. The sensitive profile preserves 13/13 scored saved region samples and improves one punctuation case in the exposed nine-frame audit, where 9/18 known items match and seven remain missed. See [sensitive profile](ocr-sensitive-profile.md). | Small and stylized text, edge and layout fidelity, representative selected-region references and a supported profile decision. Tesseract remains the launcher default today. |
| Translation | DeepL Free was exercised with a warm worker and explicit source confirmation in the review panel. The three-video batch produced 3,498 translated intervals. The historical ~251 ms median is provider timing for the saved-video test. See [DeepL](deepl-provider.md) and [video report](video-ocr-report.md). | The native viewer has no Turkish integration. Automatic admission, Turkish quality acceptance, failure handling in the product and end-to-end timing remain open. |
| Performance | Saved native OCR warm requests were roughly 1.4–1.8 s in the sensitive-profile fixtures. OpenCode logged separate CLI and timing test assignments at 19:57 local time. The inspected worktree contains the in-progress provider timing, fixture command and tests. | Build and corroborate the timing change, measure the dominant stage and compare any speedup with the same outputs and cases. Then measure capture-to-Turkish timing. |
| Verification and delivery | Latest committed checkpoint at inspection was 974410f. Earlier full Debug/Release CTest runs and subsequent focused checks are recorded in [current state](current-state.md). | Full build and tests of the final integrated commit, a clean-user setup trial, a verified supported dependency set and release instructions. |

## Work packages and ownership

The sequencing below lets product integration progress with deterministic fixtures while OCR quality and timing are investigated. A single integrator owns shared CMake registration and final integration. Recheck the current diff and handoffs before taking a file. For simultaneous assignments use separate branches/worktrees or disjoint file ownership. Each handoff should give its package ID, commit/diff, test commands and results, remaining limits and the next dependency. Report test evidence as synthetic, saved video or PS5.

### P0 · Close the existing latency measurement work · in progress

**Owner and files.** Continue with the current OpenCode owners of the Windows local OCR provider, local fixture CLI and its tests. Their current work includes include/companion/windows/local_ocr_provider.hpp, src/adapters/windows/local_ocr_provider.cpp, apps/ocr_fixture_cli/local_main.cpp, tests/local_ocr_provider_tests.cpp and related CMake entries. Consolidate their changes before assigning any overlapping work.

- Finish the offline measurement CLI, build Debug and Release and run the provider and CLI regression checks. Run the existing saved-region corpus in Release. Record startup/process creation, model readiness, scheduler submission/queue, request write, child reply wait, read and request total, plus cold/warm sample counts and failures.
- If child reply wait dominates, instrument its integrity checks, detection and recognition separately before choosing an optimization. Compare before/after on identical inputs and confirm unchanged text, failure semantics, cleanup and current integrity/deadline behavior. Use existing model/configuration first. Coordinate any runtime file overlap with P1.
- Exit evidence consists of a reproducible numeric report with p50/p95/max, hardware, profile, build and run scope. If no safe speedup is found, record where the time goes and carry the measured result into P4. Record pending and failed observations alongside successful latencies.

### P1 · Validate and improve full-region OCR · open, parallel with P0

**Owner and files.** Start in tools/ocr_fidelity_audit.py, separate offline candidates, tests/ocr_fidelity_audit_tests.py and OCR evidence docs. Keep benchmark media, references and outputs under ignored build/. Coordinate before editing the native provider or its frozen model files.

- Build a selected-region reference set from the retained videos and later confirmed PS5 captures. Include readable small/stylized labels, HUD money, names, repeated entries, multiline/outlined text, bright and dark backgrounds, real blank regions, clipped text and short transitions. Freeze images, coordinates and review rules before comparison. Keep development and reserved scenes separate and label incomplete references.
- Compare the existing engine/profiles on the same ROI. Audit missed and extra items, exact visible text, character/word edits and formatting, including punctuation, repeated text and numbers. Mark a predicted output over an incompletely annotated area as unjudged where appropriate. Reuse previous negative experiments and preserve all existing baseline data.
- Test targeted detection/layout improvements where the reference shows a miss. Preserve the full selected rectangle and raw output. Avoid guessing clipped text and dropping visible items by category or confidence. During evaluation, record any extra or conflicting OCR output and the resulting latency.
- Exit evidence includes the full-reference comparison, per-case failures and the proposed supported profile. A candidate must improve the priority misses without introducing hidden losses or material regressions. Every known omission on a readable in-scope region remains open for the complete-reading promise. User acceptance applies to the supported game/region profile after P4/P5.

### P2 · Connect DeepL to the native viewer · open, parallel with P0/P1

**Owner and files.** Own the translation request contract, bounded adapter and its fake-worker tests. Reuse tools/deepl_translation_worker.py, tools/deepl_persistent.py and the existing DeepL request/status contracts. Keep the reviewed requests in tools/translation_review.py compatible. Define any new Windows bridge under include/companion/windows/ and src/adapters/windows/. Agree the contract with P3 before touching apps/regions_debug/main.cpp.

- Define immutable translation input and result identity. Include source session, region generation, OCR epoch and observation sequence, source revision/text and acquisition-based expiry, plus provider/configuration identity where applicable. Explicitly define equivalence when identical observations refresh age so repeat text avoids redundant billing without reviving an invalid result. Any result for a changed source, expired observation or prior configuration is discarded.
- Bridge the existing warm DeepL path from the native app without putting Python, Windows or network details into the portable core. Use bounded work, owned process lifetime, cancellation, explicit deadlines, output validation and safe error codes. Reuse the existing credential path and provider policy. Preserve actual sent context and model metadata. Clear or replace an active request on an invalidation and bound any pending replacement.
- Implement confirmed-source translation first through the real viewer path with a fake worker. Design automatic admission as explicit product opt-in, using fresh eligible OCR observations with a documented policy for short/provisional text. Keep automatic OCR out of confirmed history. Preserve context on/off, and ensure previous confirmed history from a different session, selection, or scene boundary is never used. Scope any deduplication/cache to exact approved source, context, provider and settings.
- Exit evidence covers success, timeout, missing key, malformed/wrong ID, quota/rate errors, cancel/restart and shutdown. An older reply delivered after a newer source, reselection or expiry never reaches the display. Repeated identical observations, a brief single observation and a verified clear have deterministic behavior. Fake-worker tests precede the narrow real provider smoke test with the existing account.

### P3 · Finish the player workflow and recovery UI · open

**Owner and files.** Own apps/regions_debug/main.cpp and its app-owned UI fixtures. Reuse the selection and subtitle presentation paths. Agree the adapter seam with P2 first. Coordinate launcher changes with P6. UI work can start with a simulated translation completion.

- Keep the experience simple: choose the intended Chiaki window if needed, draw one area, start OCR and enable translation. Show English and Turkish, with readable multiline output and clear loading, expired, unavailable and provider error states. Keep review and correction accessible. Make the opt-in mode and context setting visible in Turkish. Avoid requiring the player to manually confirm every line in the hands-free mode.
- On resize, reconnect, stop, close or region replacement, follow the existing session/selection invalidation rules. Clear stale English/Turkish and offer the appropriate reselect/reconnect action. Handle minimized/occluded windows and no frames according to measured support. Show a recoverable error if the source or translation service is unavailable.
- Exit evidence is a generated or supplied-video run through the actual viewer with one selection, original and Turkish output, a scene change, no-frame expiry, a late reply and an orderly close. The user can continue using OCR after a translation failure. UI fixture activity must never be reported as PS5 evidence.

### P4 · Accept Turkish quality and end-to-end responsiveness · open

**Owner and files.** Own the integrated benchmark, quality references and report. Begin clean-source Turkish review in parallel. Run the measured flow once P2/P3 are integrated and use P0/P1 results to diagnose gaps.

- Hand-review clean English and Turkish pairs for idioms, negation, intent, names, numbers, game terms, tone and profanity. Include the previously reported failures where a trustworthy source is available. Judge clean-source translation separately from the raw OCR flow. Compare context on/off only on a frozen comparable set when it helps decide the default. Execution success and an HTTP response alone do not establish meaning preservation.
- Measure host acquisition to OCR/translation/display, with startup, queue, OCR, provider and UI delivery separated. Report successful-display p50/p95/max and sample counts, dropped/expired/cancelled work, recognized and translated coverage, slow/short events, and whether Turkish appeared before each evaluated source disappeared. Validate on paced supplied video or an owned source through the same viewer path. Report timing origins accurately; host-local timestamps do not include unmeasured console/network delay.
- Exit evidence is a reviewed Turkish sample set and a repeatable integrated timing report. Use it to agree the responsiveness target and supported setup with the user before claiming live readiness. Material meaning inversions, invented numbers, unresolved stale displays and unexplained missing display intervals are actionable defects. The repository currently has no agreed product-wide p95 target.

### P5 · Pass a current PS5 acceptance trial · waiting for the integrated viewer and a confirmed game target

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

1. Leave P0 with the existing owners. Assign P1 and P2 in parallel with separate files. P2 can build against the current OCR result contract and fake DeepL replies while P1 continues quality work.
2. P3 starts once the P2 interface is settled. P4 begins language review in parallel and measures the integrated viewer after P2/P3 land. P6 starts its inventory in parallel and prepares a reproducible candidate for P5.
3. P5 validates the same candidate on PS5 when the target is available. P6 completes the clean setup, final build and release evidence. Track readiness at the integrated commit, not at individual branches.

Assignment template for another model:

> Read AGENTS.md, docs/current-state.md and your package in docs/roadmap.md. Implement P[number] within its owned files. Inspect the current diff before editing and coordinate overlaps with the integrator. Use the package's exit evidence as your verification checklist. Report your diff or commit, test commands and results, limitations, and any action required before the next package. Label saved-media, generated and live evidence separately.

The first supported release is ready when the single-region English-to-Turkish workflow, source fidelity, translation quality, freshness, performance, PS5 continuity/recovery and clean setup all pass within the stated support scope. If some readable text is still missed or the integrated PS5 trial is pending, label the build experimental and list the open gates. Public publication, new installations and account/billing changes require their own authorized scope.
