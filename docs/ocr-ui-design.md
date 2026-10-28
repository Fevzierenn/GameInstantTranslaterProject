# OCR UI Integration Design

Status: step 4 resumed by the user on 2026-10-28. Architecture explicitly routed to `gpt-6-astra`; independent runtime model attestation is unavailable. This design applies [ADR 0005](adr/0005-local-ocr-orchestration.md), without changing provider, scheduling or gameplay decisions.

## Evidence and Scope

[Verified repository] `OcrScheduler` already owns conversion, crop release, identity invalidation, bounded scheduling, safe completion acceptance and asynchronous shutdown observation. The existing UI copies stable thumbnails and independently samples live thumbnails. Its direct `DestroyWindow` escape path and timer cancellation on source/fatal failures require lifecycle integration.

[Previously verified generated evidence] The pinned local Tesseract bundle/model recognizes the step 3 generated fixtures. This does not establish game OCR quality, latency or TV/controller continuity. No live target, new engine supply, translation or installation is part of this change.

## Integration Contract

- Keep OCR optional under the existing Windows OCR build option. Require `--ocr-executable` and `--ocr-tessdata` together; no flags means disabled. Reject OCR flags clearly when that adapter is not built. Do not discover engines or alter PATH. Preserve capture-only and capture-OFF builds.
- The UI thread owns one optional scheduler. Capture provider configuration by value in its worker-executed factory. After `pipeline.configure`, configure OCR with source session, `pipeline.generation()` and region count.
- Reset OCR and clear displayed text immediately on C/R editing, source/session/dimension invalidation, source failure and fatal pipeline reset. Region reuse must not expose prior text.
- Copy stable thumbnails from an emitted mutable batch, then `submit(std::move(batch))`. Keep no crop aliases; the next pipeline call must see every previous crop released. Live previews never submit OCR.
- Poll completions on the UI timer even without a fresh source frame. Refresh controls from `region_state` after submission and polling, including immediate admission failures. Do not condition display updates only on `text_changed`: pending clears visible text, so an identical successful replacement still needs rendering.
- Show per-region Turkish waiting, pending, empty-success and typed safe error states. Label read-only selectable multiline output as `Kaynak metin (İngilizce)`; keep translation explicitly unavailable. Preserve independent live/last-stable cards. Convert validated UTF-8 with `MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS)` and adapt LF to the Win32 edit control's line endings. Never log text or raw provider diagnostics.

## Lifetime

All close entry points, including Esc from focused child controls, enter one idempotent closing state. Stop new frames/submissions, invalidate and request scheduler shutdown, disable editing and keep the message pump plus cleanup timer active. Destroy the window and scheduler only after `shutdown_complete()`. A source failure must not disable OCR polling; a fatal callback must not disable close servicing. Do not detach the worker or move owner-thread controls to another thread. Self-test exits and exceptional startup/teardown paths must also stop the scheduler safely.

## Acceptance

Use generated English raster text in demo content, reusing the existing fixture rendering approach. Run real-engine UI checks only with explicit verified paths; record them separately from fake-provider checks. Preserve existing calibration and live/stable regressions. Add focused synthetic UI checks for pending-to-success/empty/error display, reset with a late result, three-region crop release, and close while work is pending or running; prove the message pump remains serviceable until cleanup completes. Ordinary CTest must neither capture the desktop nor launch the real engine. Verify Debug/Release, capture-only and capture-OFF configurations. No new ADR is needed unless implementation changes these established ownership or shutdown contracts.
