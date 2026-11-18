# Next Translation Acceptance

Active priority: [restored local OCR](ocr-local-candidate-result.md) improves saved-frame recognition but remains outside the native viewer. The opt-in warm adapter now passes native saved-frame fixtures; next confirm a current PS target and verify live source quality using -OcrEngine local before Turkish integration. See [runtime results](local-ocr-runtime.md).

Current priority override (2026-11-17): follow [the delivery roadmap](roadmap.md). Worker lifecycle/deadline reporting was corrected on 2026-11-18 (15 local tests; five affected CTest entries each in Debug/Release). The exposed adaptive OCR diagnostic is now complete with no accepted candidate; see [results](ocr-adaptive-probe-result.md). User now requires all visible region text. The full-region layout comparison has no accepted candidate; follow [the updated result and next step](ocr-full-region-result.md). Warm transport timing does not establish full reliability or PS5 end-to-end latency. Model policy is Sol / medium, without a mandatory Astra manager. Older results below remain historical evidence.

Current checkpoint: 2026-11-17 real DeepL inference runs on the free endpoint through a persistent warm worker (~250 ms). A Phase-1 live demo (video → continuous OCR → auto DeepL → Turkish timeline, 42 subtitles) proved the pipeline end-to-end but exposed **OCR source quality** as the real bottleneck. Context is a user setting (`context: on|off`, default on). [DeepL contract](deepl-provider.md), [live demo and OCR diagnosis](live-demo-ocr-diagnosis.md).

1. Done: the user saved the key and confirmed the one-time 1,000,000-character free trial (not monthly). The key never appears in chat, tracked files or logs.
2. Done: real inference ran on the free endpoint through the persistent worker, and the live demo auto-translated a 60–120 s segment. Results are private.
3. Context is now a user setting (`context: on|off` in deepl.json, `--context on|off` on the panel, `-Context` on the launcher; default on = last 4). A 10-pair clean A/B was mixed and DeepL is non-deterministic; the user leaned context-free. Do not assert either variant as the accepted one.
4. **Open, highest value: OCR source quality.** Bright game backgrounds (ROI ~96% white) make the white subtitle lose contrast; `glyph_mask_v3` falls back; auto tight-box detection fails. The region must stay user-selected (regions_debug). Build a user-selected-region ADAPTIVE-preprocessing + text-cleanup prototype (Python first), measure on the same frames, then port to the C++ OCR pipeline.
5. Keep Gemini explicitly disabled, its marker intact and historical failed branches unchanged. Argos quality is rejected; local Qwen first attempt failed and its owned service is stopped. No silent completion/retry/tuning of those branches.
6. Only after OCR/translation quality acceptance, confirm a live game target and revisit PS5/chiaki-ng TV/controller continuity. The transport is fast/reliable enough (~250 ms) for the live capture→OCR→translate loop.

No account creation, Terms acceptance, paid upgrade, credential revocation, global installation, media upload, commit or push was performed by this implementation.

No account creation, Terms acceptance, paid upgrade, credential revocation, global installation, media upload, commit or push was performed by this implementation.
