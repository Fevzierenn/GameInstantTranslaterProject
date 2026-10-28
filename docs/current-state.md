# Session Handoff

Checkpoint: 2026-10-28. Bounded temporal subtitle presentation implemented and verified; [verification](temporal-presentation-verification.md). Earlier local checkpoints: `0cf9178` (OCR core/provider), `7261b08` (engine fixtures), `c8336a7` (UI), `66dfca8` (video baseline), `4a0d102` (experimental recognition quality). Current changes add presentation behavior; known recognition defects remain. Local commits authorized; push deferred, no remote configured. Read first; replace stale state, preserve evidence labels, never record secrets.

## Accepted Direction and Priority

Windows-first English PS5 text to Turkish; mobile later. Preserve TV/controller gameplay, external chiaki-ng and portable C++20 core/private C17 Windows boundary. [Architecture](task-1-architecture.md), [ADRs](adr/).

User priority: faithful, complete source text before translation. API success/nonempty text is not correctness. Measure exact matches, CER/WER, missed/false subtitles, freshness and coverage. Do not infer universal error-free recognition or translation readiness from a small corpus. A confidence-free single observation is not confirmed translation input.

## Verified Foundation

- [M0](m0-status.md): user-reported30+minutes/controller restart/secondary-account streaming passed for that setup, not universal isolation.
- [M2](m2-verification.md): native capture245frames/5.01s and valid1920x1080PNG, not decoded FPS or translation latency.
- [M3/UI](ocr-ui-verification.md): calibrated three regions, independent live/stable cards and OCR source/status UI implemented. Earlier live-region transition has tentative user support; generated OCR/UI checks are separate from game evidence.
- [Engine](ocr-engine-verification.md): pinned Tesseract5.5.3.20260724/Leptonica1.87.0/fast English passed generated fixtures. [Provenance](ocr-engine-manifest.json). Original [video baseline](video-validation.md):1/5 exact,3empty;555 paced frames produced0 stable OCR submissions. Do not erase this failed baseline.

## Current Experimental Increment

[ADR0006](adr/0006-subtitle-admission-and-quality.md) implements opt-in ROI sampling independent of RGB stability, finish-active/latest-pending scheduling, acquisition-based1500ms recognition age/display TTL, saturated time math and atomic has_work including posted completions. One worker, three pending slots and aggregate20MiB OCR image/scratch budget remain. Default stable policy is preserved. `glyph_union_v2` is explicit bright-on-dark1080p component/line localization, with full-ROI fallback when uncertain, not a general detector.

Coordinator integrated Release comparison on identical wide-band inputs: raw0/13 vs prepared12/13 exact. Nine cases were development/exposed; four fresh post-freeze one-line stills passed4/4 (CER0/144,WER0/25). Exposed two-line180 still has3char/2word edits. Prepared mode FAILS the unchanged white-backplate/black-text generated UI expected-text check. No natural negatives/event-recall corpus exists; keep profile experimental.

Admission-only20s accepted60 successful observations. Prepared3x20s accepted181 INCLUDING12empty; these are jobs, not correct subtitle events. Max reported local sample age740ms, not PS5 latency. No frame PTS: installed VLC3.0.8 supplies actual rendered callback time, explicitly rescaled1080p from4K AV1 (MF lacks decoder). User media/valid previews/manual references/safe counters stay ignored/local. Never run retired vlc_probe.exe.disabled or use invalid compressed-MF pseudo-previews.

Coordinator Debug/Release fullCTest34/34 each; capture-OFF9/9; capture-only19/19. Explicit fake UI and actual-engine subtitle UI WITHOUT preparation passed both builds including no-frameTTL. Subsequent test-command-only UI branch rebuilt and17 relevant parser tests passed per build. Prepared contrasting-style failure remains documented. Final rebuilds warnings-free; independent Sol read-only review has no blocking code finding. [Quality plan](subtitle-quality-plan.md) distinguishes passing infrastructure from open promotion gates.

## Exact Next Step

The Sol-implemented temporal presentation increment is complete; [verification](temporal-presentation-verification.md), [contract](temporal-presentation-plan.md). Separate owner-thread SubtitlePresentation consumes accepted results: immediate provisional whole text, exact repeats on distinct fresh acquisitions -> temporal_agreement, first empty/failure retains text without TTL renewal and breaks streak, two consecutive accepted empties clear. Displayed and latest-observed identity/time are separate; no-frame expiry and reset/epoch rules are enforced. Legacy default is preserved. Temporal agreement is NOT correctness confidence, semantic completeness or translation eligibility.

Coordinator Debug/Release CTest35/35 each, capture-OFF10/10, capture-only20/20 passed; fake/generated actual-engine RAW subtitle UI passed both builds with two acquisitions, agreement and no-frame TTL. Independent read-only Sol review has no blocking finding. Two20s supplied-video replays processed124 successful observations including9empty;77agreement observations are repeats, not correct/unique subtitle events. There were2actual empty clears; no annotated event-accuracy or flicker benchmark exists. Known white-backplate prepared failure and exposed180 two-line mismatch remain unchanged; no recipe/model tuning occurred.

Next: annotated natural negatives/two-line/style/short-event corpus, then measure recognition and temporal event quality before promotion. No live PS5 target or translation provider/confirmed-input contract exists. Keep current modes experimental. Reuse pinned source/runtime, protect heldout splits, and never tune per expected string or claim that repeated wrong OCR is confirmed truth.

## Runtime and Session Rules

Verified runtime: ignored `build/ocr-dependencies/tesseract-5.5.3/` contains exe, matching DLLs and tessdata/eng.traineddata. No installer/registry/PATH changes. Ignored dependencies/media/logs are not protected by Git backups; ignored build/session-backup contains committed history only and is not off-disk protection.

Turkish conversation; English engineering files. Significant design explicitly Astra, implementation Sol; routing is not runtime attestation. Selected public summaries: tools/write-agent-event.ps1 and tools/watch-agents.ps1. Never log recognized text, raw diagnostics, secrets or private reasoning; never print ignored .env.

UI paired engine flags: --ocr-executable/--ocr-tessdata; experimental --ocr-subtitle-mode and optional --ocr-subtitle-prepare. Video tool: --subtitle-mode / --prepare-subtitles. No flags preserves baseline. Debug/Release caches currently enable OCR/video tool; fresh CMake defaults remain OFF. Build with cmake --build --preset debug/release; CTest never opens user media/real engine. Follow README/quality results for explicit commands.

Keep existing debug windows open; check before relaunching. No live console target currently confirmed. No game input, account/upstream changes, media upload or capture export. Push explicitly deferred. Reuse verified engine/account research; no new dependency install performed by this increment.
