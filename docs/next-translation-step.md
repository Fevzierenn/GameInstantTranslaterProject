# Next Translation Acceptance

Current checkpoint: 2026-11-17 real DeepL inference runs on the free endpoint through a persistent warm worker (full 60–120 s segment, 27/27 lines at ~250 ms median). Context-aware versus context-free was compared on 10 clean pairs: the `context` field changes wording but is not a clear win, and DeepL output is non-deterministic. [DeepL contract/validation](deepl-provider.md).

1. Done: the user saved the key and confirmed the one-time 1,000,000-character free trial (not monthly). The key never appears in chat, tracked files or logs.
2. Done: real inference ran on the free endpoint through the persistent worker. The frozen nine-case runner remains available but was not the live path; results are private.
3. Open: assess the actual Turkish for meaning, omissions, names/numbers, negation, idioms and tone, and decide the context policy. The user leaned context-free; the clean A/B was mixed (context helped some lines, hurt others). Do not assert either variant as the accepted one yet.
4. Keep Gemini explicitly disabled, its marker intact and historical failed branches unchanged. Argos quality is rejected; local Qwen first attempt failed and its owned service is stopped. No silent completion/retry/tuning of those branches.
5. Only after translation quality/context acceptance, confirm a live game target and revisit PS5/chiaki-ng TV/controller continuity. The transport is now fast/reliable enough (~250 ms) to build the live capture→OCR→translate loop, which does not yet exist.

No account creation, Terms acceptance, paid upgrade, credential revocation, global installation, media upload, commit or push was performed by this implementation.
