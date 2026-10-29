# Session Handoff

Checkpoint: 2026-10-30. Sol implemented explicit glyph_mask_v3; prior-session verification is complete and closeout docs are updated. [Results](source-fidelity-verification.md), [Astra design and future context contract](source-fidelity-plan.md). Previous local commits: 4c6fb79 (corpus tooling),09513c5 (temporal),4a0d102 (v2),66dfca8 (video baseline). Current work changes native preparation/provenance and opt-in callers; general quality/translation are NOT ready. Local commits authorized; push deferred, no remote configured. Read first; replace stale state, preserve evidence labels, never record secrets.

## Accepted Direction and Priority

Windows-first English PS5 text to Turkish, mobile later; preserve TV/controller gameplay, external chiaki-ng and portable C++20/private C17 boundary. [Architecture](task-1-architecture.md), [ADRs](adr/). User requires faithful complete source text and context-aware translation without missed details. Fix recognition defects; evaluation tooling alone is not a recognition improvement. Context must not invent OCR words/speakers. Exact repetition/nonempty/API success is not correctness or translation eligibility.

## Verified Foundation

[M0](m0-status.md): user-reported30+minutes/controller restart/secondary-account streaming passed for that setup only. [M2](m2-verification.md):245frames/5.01s and valid1920x1080PNG, not translation latency. [M3/UI](ocr-ui-verification.md): three calibrated regions and source/status UI. [Engine](ocr-engine-verification.md): pinned Tesseract5.5.3.20260724/Leptonica1.87.0/fast English. Historical [video baseline](video-validation.md)1/5 exact,3empty and555frames/0stable submissions remains failed evidence.

## Current Source Fidelity Evidence

V3 retains original inverted gray around accepted components and a fixed clipped1px neighborhood; tiny eligible punctuation remains without selecting/expanding the union. Bright-majority full/selected ROI and no-candidate cases use unchanged full ROI, never a negative decision. Existing1080p/component/max-two-line assumptions remain. Baseline/v2 unchanged; new profile is opt-in. No word repair, extra provider call or new model. Shared20MiB original/scratch/output ledger, one worker, three pending slots, age/identity/cancel semantics remain. Result profile/original/selected bounds are scheduler-authored; provider forgery is overwritten.

Coordinator final native retained13: v212/13 vs v313/13 exact (3/429char,2/82word edits ->0). Subsequent11: v29/10 vs v310/10 exact (3/326char,2/63word ->0), negativeFP0/1. Sets overlap180; do not sum as independent evidence. The first binary mask broke previously exact150; final gray+halo fixes it and180, with all retained positives exact. Unchanged generated white-backplate Win32 UI passes V3 through full-ROI fallback in Debug/Release, including2acquisitions/agreement/no-frameTTL. Integrated Release180/150 are exact; expected CRLF comparator bug separately fixed and verified against LF-equivalent reference, with originals unchanged.

General quality gate remains OPEN: synthetic development V3=3/6 exact,CER81/341,WER17/61,negativeFP1/2; sealed post-freeze V3=2/3,CER31/195,WER6/35,negativeFP1/1. V2 sealed1/3; outlined text and text-free texture still fail. No tuning after sealed results; those cases are now exposed. Do not imply complete-source detection, error-free recognition, general accuracy or translation readiness from retained still successes.

Coordinator Debug/Release fullbuild+CTest51/51 each; capture-OFF/OCR-ON/video-ON18/18; capture-ON/OCR-OFF21/21. Final comparator-only follow-up rebuilt video targets and passed8focused checks per Debug/Release/capture-OFF. Python/native helper tests16/16 per Debug/Release; fake UI passed both. Sol reported32-case native Debug/Release byte/geometry parity; independent review has no remaining native/CLI correctness finding. No PS5/live evidence. Natural stream owner-preparation timing/event accuracy not measured.

Temporal layer remains provisional whole text, two exact fresh observations as agreement, one empty/error retains without TTL renewal, two consecutive empties clear, no-frame1500ms expiry. Displayed/latest identity remain separate. Agreement is NOT truth. Historical stream observations/counters are not correct subtitle counts.

## Exact Next Step

Next target unsupported outlined/background and false-positive cases with a measured stronger text-presence/localization/recognition approach. Keep failed cases unchanged as development regressions and freeze new references before tuning. No new model/dependency installation or live trial has been performed. Reuse evidence rather than adding per-string rules or another unchecked threshold sweep.

Context/translation is DESIGN ONLY: whole observations with chronology/provenance, bounded history, reset/invalidation, no inferred speakers/word merging; bilingual quality must preserve meaning/negation/numbers/names/conditions/tone. No dialogue store, scene detector, translation provider or validated confirmed-input contract exists. Do not attach automatic translation while these source-quality failures remain. Short-event recall, natural negative episodes, cross-game/resolution coverage, live PS5/controller continuity and Turkish quality require separate evidence.

## Runtime and Session Rules

Verified runtime: ignored `build/ocr-dependencies/tesseract-5.5.3/` contains exe, matching DLLs and tessdata/eng.traineddata. No installer/registry/PATH changes. Ignored dependencies/media/logs are not protected by Git backups; ignored build/session-backup contains committed history only and is not off-disk protection.

Turkish conversation; English engineering files. Significant design explicitly Astra, implementation Sol; routing is not runtime attestation. Selected public summaries: tools/write-agent-event.ps1 and tools/watch-agents.ps1. Never log recognized text, raw diagnostics, secrets or private reasoning; never print ignored .env.

UI paired engine flags: --ocr-executable/--ocr-tessdata; experimental --ocr-subtitle-mode plus optional --ocr-subtitle-profile glyph_mask_v3. Video: --subtitle-mode / --subtitle-profile glyph_mask_v3. Named profiles also accept glyph_union_v2; old --ocr-subtitle-prepare / --prepare-subtitles remain v2. Conflicting selectors reject. No flags preserves baseline. Debug/Release caches currently enable OCR/video tool; fresh CMake defaults remain OFF. Build with cmake --build --preset debug/release; CTest never opens user media/real engine. Follow README/quality results for explicit commands.

Keep existing debug windows open; check before relaunching. No live console target currently confirmed. No game input, account/upstream changes, media upload or capture export. Push explicitly deferred. Reuse verified engine/account research; no new dependency install performed by this increment.
