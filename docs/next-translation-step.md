# Next Translation Step

Status: local checkpoint requested by the user on 2026-11-17. The repaired offline prepared-example viewer is delivered. Genuine model translation and continuous-video integration remain unfinished. No new model supply, inference, media processing or PS5 connection was performed for this checkpoint.

## Use the supplied video first

The next development input is the existing user-supplied local GTA video, not a live PlayStation session. The user does not need to connect or change the console for this step. Reuse a bounded interval and keep all frames, OCR, corrections and translations in ignored local storage. Do not upload dialogue or media.

First complete a genuine provider behind the existing explicit source-confirmation action. A sentence absent from the prepared bundle must produce model output; exact prepared lookup is not evidence of inference. Preserve original OCR separately, allow source correction, and bind each result to the exact confirmed source, frame, session and revision. Edits, navigation and shutdown must invalidate pending work and prevent late results from reaching the current display.

The existing [provider design](translation-provider-design.md) recommends a local Argos English-to-Turkish model through isolated CTranslate2 and SentencePiece. This is a context-free baseline: it does not use previous dialogue to resolve meaning. The project's eventual context-aware translation requirement remains open. Model availability, compatibility, actual package notices, quality and latency require verification; no configured paid API is established.

## Preserve unfinished work honestly

`tools/local_translation_worker.py` is an experimental, unintegrated draft. It has no tested UI supervisor, owned Windows Job, cancellation/deadline/output-bound enforcement or provider test suite. Its decoding options do not yet fully match the design. Do not invoke it as a production provider or describe it as ready.

`video_review_export --continuous` is also experimental. Its producer permits up to 64 observations while the current viewer accepts at most 12. Its growing in-progress manifest is not a live panel input. Reconcile the schema/limits and implement bounded delivery before attempting the planned continuous run. Existing still-export tests do not validate continuous playback. The in-process decoder shutdown is not a proven hard deadline.

## Acceptance order

1. Verify bounded isolated model supply and exact tokenizer/model/dependency bindings without changing the existing OCR environment or global settings.
2. Complete and test the provider supervisor, cancellation and stale-result rejection. Keep prepared and model-produced translations visibly distinct.
3. Run actual inference on invented arbitrary text and a bounded set of reviewed video sources. Record startup/inference timing and failed translations unchanged. Assess Turkish meaning, negation, numbers, names and tone separately from process success.
4. Complete the video producer/viewer integration, then run one continuous 30-second interval with explicit sampling bounds. Record observations, dropped/replaced work, failures and clean shutdown. New OCR remains provisional until confirmed; this does not yet prove unattended translation or complete subtitle recall.
5. After these file-based gates pass, explicitly confirm the live game target and connect the established PS5/chiaki-ng setup. Verify TV/controller continuity again, then measure capture-to-display delay and translation behavior during gameplay.

No console launch, account/settings change, fresh OCR experiment, dependency install, push or publication is part of the checkpoint commit itself. Historical PS5 feasibility and offline examples remain separate evidence.
