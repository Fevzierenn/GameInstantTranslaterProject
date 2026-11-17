# Next Translation Acceptance

Current checkpoint: 2026-11-17 DeepL adapter, source-review UI and separate masked credential setup are implemented and offline-tested. [DeepL contract/validation](deepl-provider.md). Actual DeepL inference is pending the user's key and Developer trial confirmation; no performance or Turkish-quality result is established.

1. User independently creates DeepL API Developer access (one-time1,000,000-character trial, not monthly renewal), verifies available free quota without a paid upgrade, and enters the key only in the open masked local setup window. Never request/print a key in chat or logs.
2. Once saved, verify only key-file existence and configuration confirmation. Run the frozen nine-case private compare-deepl.local.py pass. Preserve actual text/timings/model_type_used/billed-character metadata privately. Stop at the first error with remaining cases unstarted; no automatic retry or host/model/paid fallback.
3. Show actual model-produced Turkish in the existing confirmed-source review panel. Assess meaning, omissions, names/numbers, negation, idioms and tone separately from success status. Measure request delay and continuity; DeepL is a candidate, not a promised winner. The model_type parameter is a goal, not exact model identity.
4. Keep Gemini explicitly disabled, its marker intact and historical failed branches unchanged. Argos quality is rejected; local Qwen first attempt failed and its owned service is stopped. No silent completion/retry/tuning of those branches.
5. Only after translation quality/latency/continuity acceptance, confirm a live game target and revisit PS5/chiaki-ng TV/controller continuity. No PS5 connection is needed now.

No account creation, Terms acceptance, paid upgrade, credential revocation, global installation, media upload, commit or push was performed by this implementation.
