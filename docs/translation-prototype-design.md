# Offline Confirmed-Text Translation Prototype

Status: implementation design for the user's 2026-11-13 authorization to use the supplied GTA video and build the discussed review prototype autonomously. Architecture routing: `gpt-6-astra`; the architect's runtime developer message explicitly identifies that model. This is not independent infrastructure attestation. Implementation is routed to Sol.

## Outcome and evidence boundary

Deliver an executable local workflow: selected video observations -> original image and provisional OCR -> editable English -> explicit source confirmation -> a corresponding Turkish translation. The user can inspect actual video-derived examples, correct recognition, and see where translation coverage ends.

The existing C++20 frame, region, OCR scheduler and Windows Tesseract adapter are verified implementation seams. The private C17 libVLC bridge supplies owned rendered-frame copies with approximate player position, not original frame PTS. The coordinator reports that Python 3.14 and standard-library Tkinter are available. No installed translation engine or authorized configured external provider is established. Therefore the initial Turkish results are assistant-authored prepared translations imported from a private sidecar. Label this provenance visibly; do not describe lookup time as translation inference latency or claim automatic arbitrary-text translation.

Use a bounded sample from one at-most-60-second interval of the newly supplied video. The first demonstrable delivery targets 6–12 observations, with empty/error observations preserved. It does not establish all-video subtitle recall, OCR accuracy, live latency, or current PS5/controller continuity. Historical recognition candidates and the unused sealed reserve are outside this increment.

## Components and ownership

1. A new opt-in `video_review_export` native application owns offline sampling and explicit private artifact export. Reuse `tools/video_validation/vlc_bridge.*`, `OcrScheduler`, existing region/preparation contracts and `TesseractCliProvider`. Keep the historical validation CLI and live `regions_debug` behavior intact. Sol export worker owns its new application, CMake wiring and relevant tests.
2. `tools/translation_review.py` provides a standard-library Tkinter desktop panel. It owns local manifest parsing, bounded P6 PPM preview loading without a new image library, source editing/confirmation, exact prepared-translation lookup and local review export. Its Sol worker owns panel, launcher and tests. The exporter and panel agree on this narrow PPM subset rather than adding a general image parser.
3. The coordinator owns the private video-derived sample manifest and assistant-authored translation sidecar, plus final evidence and handoff. Images, OCR text, source corrections and translations remain in ignored local output. Committed tests contain generated images and invented dialogue only.

No new portable-core behavior is required. Native video/OCR types remain outside a future portable translation contract. This offline panel is a development application, not a replacement live architecture.

## Export and artifact contract

Agree one versioned manifest between workers before integration. Each observation must have a unique stable ID, selected source identity, requested/approximate media position, rendered dimensions, normalized ROI, preparation profile, OCR status, raw OCR text and image reference. Keep source OCR separate from edited source; record no confidence value because the current adapter supplies none. Bind images and imported translations to content hashes computed by the exporter or trusted preparation layer. A caller-supplied path or filename alone is insufficient provenance.

Use explicit absolute local media, VLC and Tesseract paths, without shell execution or PATH engine discovery. Output creation is opt-in under ignored local storage; fail rather than silently overwrite existing runs. Do not print dialogue or raw child diagnostics to orchestration logs. Report bounded status/count/timing information there.

Suggested upper bounds: 12 exported observations per run, a 60-second selected interval, 1920x1080 rendered frames, existing 20 MiB OCR allocation ledger, one active OCR job, and finite decoder/OCR shutdown deadlines. The review importer should reject oversized input before allocation: at most 64 observations, 16 KiB UTF-8 per source/translation and 2 MiB JSON manifests. Load one preview at a time, with explicit dimension and byte limits. Use stricter existing native bounds where applicable. These are development limits, not measured production throughput targets.

Decoder controls and shutdown stay on their owner thread. Copy borrowed callback pixels before returning. Quiesce callbacks before releasing delivery state. The UI thread owns widgets and review state; background work, if introduced, returns immutable results tagged with the current generation and never touches Tk widgets.

## Confirmation and translation identity

States are `provisional`, `edited`, `confirmed`, `translation_available` and `translation_unavailable`, with failure status separately visible. Empty/error OCR can be corrected manually but cannot silently count as successful recognition. Confirmation means the user accepted the displayed English; it is not a measured accuracy score.

Each edit invalidates confirmation and immediately clears the visible Turkish result. Selecting another observation clears any previous result before displaying the new record. A confirmation action reads the current editor value, rejects empty/oversized text and establishes the current revision. Only that revision may receive a translation. Reload, source/ROI change, session change and closing invalidate pending results. Stale completion tokens must never update the current record.

Prepared translations bind to the source video/sample identity, observation ID/image hash, exact reviewed English, language pair `en` -> `tr`, and an explicit prepared-context identifier/version. Line-ending normalization and outer ASCII-whitespace trimming may be shared; preserve case, internal spacing, punctuation, numbers and Unicode. No fuzzy lookup, word repair, concatenation or fallback to a different observation. Unmatched edited text shows a clear Turkish message that a translation for this text is not prepared. Returning to the exact prepared text requires confirmation again.

Preserve the assistant-reviewed source correction in its own field with provenance. Never label it user-confirmed merely because the assistant inspected the image. Initial UI confirmation flags are false. Imported translations are actual authored translations, not mocks; provenance still distinguishes them from output produced by an installed runtime provider.

## Context and language quality

For this prepared sample, context consists of explicitly reviewed neighboring observations within a declared scene. Record that static context with the translation bundle; it does not grow silently from unconfirmed OCR. Do not infer speakers from the video title or character appearance. Translation should preserve meaning, negation, names, numbers, conditions, profanity and tone where present.

If any reviewed source used as a translation's context changes, invalidate that dependent translation until a new matching bundle is imported. A simpler first version can mark each prepared translation as independently reviewed with no dynamic history, using a fixed context identifier. Do not advertise dynamic context-aware runtime translation in that version. A future genuine provider may receive a bounded chronological history of confirmed whole observations and must include its context revision in request/result identity; implementing a provider is a later concrete configuration step.

## Validation and acceptance

- Native Debug and Release builds and relevant CTest checks pass; normal CTest does not open user media. A separately invoked supplied-video run exports bounded real observations and shuts down cleanly.
- Review tests reject malformed/oversized manifests, invalid/escaping image references and unsupported PPM bounds. Unicode Turkish text round-trips without corruption.
- Editing a confirmed source hides its translation; exact confirmation selects only the matching prepared translation; an unmatched edit yields unavailable; record switches never retain another record's result.
- Source/session/context mismatch prevents import or translation selection. Synthetic fixtures cover provenance and state transitions; they are not OCR/translation quality evidence.
- A local end-to-end demonstration uses the actual supplied video, visually inspected source and real assistant-authored Turkish text. Report sample count, OCR statuses, manual corrections and translation provenance without treating authored corrections as OCR successes.
- Record video extraction, OCR and review/lookup timing separately. No PS5-to-Turkish latency or all-video recall claim is allowed from this demonstration.

The handoff must explicitly state whether the deliverable covers only prepared examples or includes a genuine configured translation provider. A working prepared review prototype is useful, but arbitrary confirmed text remains untranslated until that provider or a matching authored import exists.
