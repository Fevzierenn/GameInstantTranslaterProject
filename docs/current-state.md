# Session Handoff

Checkpoint: 2026-10-29. Reproducible local OCR corpus tooling and paired still evaluation complete; [verification](subtitle-corpus-verification.md). Bounded temporal subtitle presentation is retained; [verification](temporal-presentation-verification.md). Earlier local checkpoints: `0cf9178` (OCR core/provider), `7261b08` (engine fixtures), `c8336a7` (UI), `66dfca8` (video baseline), `4a0d102` (experimental recognition quality), `09513c5` (temporal presentation). Current changes add evaluation tooling/evidence; production recognition and presentation remain unchanged. Local commits authorized; push deferred, no remote configured. Read first; replace stale state, preserve evidence labels, never record secrets.

## Accepted Direction and Priority

Windows-first English PS5 text to Turkish; mobile later. Preserve TV/controller gameplay, external chiaki-ng and portable C++20 core/private C17 Windows boundary. [Architecture](task-1-architecture.md), [ADRs](adr/).

User priority: faithful, complete source text before translation. API success/nonempty text is not correctness. Measure exact matches, CER/WER, missed/false subtitles, freshness and coverage. Do not infer universal error-free recognition or translation readiness from a small corpus. A confidence-free single observation is not confirmed translation input.

## Verified Foundation

- [M0](m0-status.md): user-reported30+minutes/controller restart/secondary-account streaming passed for that setup, not universal isolation.
- [M2](m2-verification.md): native capture245frames/5.01s and valid1920x1080PNG, not decoded FPS or translation latency.
- [M3/UI](ocr-ui-verification.md): calibrated three regions, independent live/stable cards and OCR source/status UI implemented. Earlier live-region transition has tentative user support; generated OCR/UI checks are separate from game evidence.
- [Engine](ocr-engine-verification.md): pinned Tesseract5.5.3.20260724/Leptonica1.87.0/fast English passed generated fixtures. [Provenance](ocr-engine-manifest.json). Original [video baseline](video-validation.md):1/5 exact,3empty;555 paced frames produced0 stable OCR submissions. Do not erase this failed baseline.

## Retained Experimental Recognition Policy

[ADR0006](adr/0006-subtitle-admission-and-quality.md) implements opt-in ROI sampling independent of RGB stability, finish-active/latest-pending scheduling and acquisition-based1500ms recognition age/display TTL. One worker, three pending slots and aggregate20MiB OCR image/scratch budget remain; default stable policy is preserved. glyph_union_v2 is explicit bright-on-dark1080p component/two-line localization with full-ROI fallback, not a general detector.

[First-increment results](subtitle-quality-results.md): same broad ROI raw0/13 vs prepared12/13 exact; fresh post-freeze one-line stills4/4 (CER0/144,WER0/25). Exposed180 retained3char/2word edits; prepared white-backplate/black-text generated UI FAILED unchanged expected text. Do not hide those counterexamples. The later corpus adds only one natural negative; no annotated event corpus exists. [Quality plan](subtitle-quality-plan.md) keeps promotion gates open.

Installed VLC3.0.8 supplies rendered callback time without source PTS, explicitly rescaled1080p from4K AV1 (MF lacks decoder). User media, valid previews, references and counters stay ignored/local. Never run retired vlc_probe.exe.disabled or use invalid compressed-MF pseudo-previews. Historical admission-only20s accepted60 observations; prepared3x20s accepted181 INCLUDING12empty. Jobs are not correct subtitle events; local acquisition ages are not PS5 latency.

## Latest Corpus Evidence and Exact Next Step

Sol implemented opt-in tools/subtitle_quality.py plus a small native preparation helper and generated tests; [usage/schema](../tools/subtitle_quality.md), [results](subtitle-corpus-verification.md). No production algorithm/UI/CMake change. Frozen manifest-v2 and references stay ignored/local under build/quality-corpus. Eleven cases: nine prospective same-video (eight one-line positives, one natural no-text ROI), two exposed development regressions (one single-line, unchanged two-line180). Annotation preceded OCR; schema correction also preceded OCR. No fresh two-line/style diversity or event timing exists.

Coordinator final paired run-002: raw2/10 vs prepared9/10 exact positives; CER edits408/326 vs3/326; WER edits140/63 vs2/63. Prospective positives raw2/8 vs prepared8/8 exact. Negative false positives0/1 each. No provider failures; prepared10candidates/1full-ROI fallback. Old180 still3char/2word errors, prepared white-backplate failure remains historical/unrepaired. One negative and same-video one-line success do not establish a general detector or game readiness. Final rerun matched initial aggregate/groups; source hashes verified. Debug/Release helper focused tests15/15 each; independent Sol read-only review found no blocking issue and optional schema fix was regression-tested. Earlier full application35/35 Debug/Release, capture-OFF10/10 and capture-only20/20 results remain historical, not rerun for tooling-only changes.

Temporal presentation is implemented in explicit subtitle modes: provisional whole text immediately, exact distinct fresh repeats as temporal_agreement, first empty/failure retains without TTL renewal and breaks streak, two consecutive empties clear, no-frame TTL expires. Displayed/latest identities remain separate. Two20s historical media replays accepted124observations including9empty and77agreement observations; these are not correct/unique subtitle counts. Agreement is NOT correctness confidence, completeness or translation eligibility.

Next: expand annotated multiline/contrasting-polarity/style and natural-negative comparisons before selecting a bounded recognition/preparation improvement. Keep exposed cases as regressions and freeze prospective references before tuning. Event recall/short-event loss/flicker/freshness need separate annotations; no source PTS or trustworthy event durations exist. No confirmed live PS5 target, translation provider or confirmed-input contract exists. Keep modes experimental; no new installs or automatic translation authorized by this increment.

## Runtime and Session Rules

Verified runtime: ignored `build/ocr-dependencies/tesseract-5.5.3/` contains exe, matching DLLs and tessdata/eng.traineddata. No installer/registry/PATH changes. Ignored dependencies/media/logs are not protected by Git backups; ignored build/session-backup contains committed history only and is not off-disk protection.

Turkish conversation; English engineering files. Significant design explicitly Astra, implementation Sol; routing is not runtime attestation. Selected public summaries: tools/write-agent-event.ps1 and tools/watch-agents.ps1. Never log recognized text, raw diagnostics, secrets or private reasoning; never print ignored .env.

UI paired engine flags: --ocr-executable/--ocr-tessdata; experimental --ocr-subtitle-mode and optional --ocr-subtitle-prepare. Video tool: --subtitle-mode / --prepare-subtitles. No flags preserves baseline. Debug/Release caches currently enable OCR/video tool; fresh CMake defaults remain OFF. Build with cmake --build --preset debug/release; CTest never opens user media/real engine. Follow README/quality results for explicit commands.

Keep existing debug windows open; check before relaunching. No live console target currently confirmed. No game input, account/upstream changes, media upload or capture export. Push explicitly deferred. Reuse verified engine/account research; no new dependency install performed by this increment.
