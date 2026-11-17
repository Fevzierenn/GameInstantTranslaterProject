# Local Runtime Translation and Continuous Video Slice

Status: architecture recommendation for the user's authorized continuation on 2026-11-13, implemented and exercised in the bounded development slice on 2026-11-17. See [runtime results](translation-runtime-result.md) for actual compatibility, supply, timing and remaining quality gates. Requested/configured architect: `gpt-6-astra`; the runtime developer explicitly identifies that model, not an independent infrastructure attestation. Sol owns implementation. This supersedes the prepared-only delivery choice in [the prototype design](translation-prototype-design.md), preserving its confirmation and provenance requirements.

## Decision and evidence

Use the Argos English-to-Turkish 1.5 package through a minimal, isolated CTranslate2 4.9.0 and SentencePiece 0.2.3 Python adapter. Do not install the complete Argos sentence-splitting stack. A confirmed subtitle observation is the complete input unit; do not split, repair, concatenate or infer missing OCR words. This is a context-free local translation baseline, not a conversational model.

[Verified primary sources] The official package index lists `translate-en_tr-1_5.argosmodel`. Both selected dependencies publish ordinary CPython 3.14 Windows amd64 wheels. [Coordinator environment evidence] Only Python 3.14 is available; no configured paid-provider credentials or installed translation provider was found. [Unverified until local supply] Package size, archive contents, model-specific license notices, CTranslate2 format compatibility, usable Turkish quality and actual latency. Wheel availability alone proves none of these.

Keep the existing portable C++20 core and private C17 bridge unchanged. The development Python panel is the owner of confirmation state; a private subprocess adapter is the provider boundary. Do not reopen the stopped OCR beam comparison or alter its guards.

## Supply and provenance

The coordinator owns supply under ignored `build/`, using a dedicated virtual environment, explicit executable paths and binary wheels only. Do not change global Python, PATH, the RapidOCR environment or user settings. Pin versions and the exact resolved dependency wheels; record download URLs, byte sizes, SHA-256 hashes, Python ABI and installed versions in a private supply manifest. Model download source is `https://argos-net.com/v1/translate-en_tr-1_5.argosmodel`; retain the corresponding fetched index digest. A locally computed digest establishes reproducibility, not publisher authentication.

Bound the model archive to 256 MiB, dependency wheel downloads collectively to 128 MiB, and model extraction to 1 GiB and 128 entries. Enforce streaming byte limits even without a trustworthy Content-Length. Reject escaping/absolute archive paths, links, duplicate destinations and expansion beyond the bound. Preserve package metadata, license notices and tokenizer/model files. Do not deserialize Python pickle or run archive scripts. Verify metadata says English to Turkish and that the tokenizer contract is SentencePiece before selecting this adapter; otherwise fail with a specific incompatibility.

The Argos software has an MIT license and its index README states MIT/CC0 licensing. Neither establishes that every downloaded model has identical terms: inspect and retain the actual package notices, recording absent notices honestly. This slice is a private local experiment; no redistribution or packaging claim follows. Inference receives no network access requirement and never uploads dialogue.

## Provider contract and lifetime

Input is immutable and includes request UUID/generation, session and manifest identity, observation and frame digest, exact normalized confirmed source plus revision, language pair, scene/context revision and provider fingerprint. Preserve existing source normalization only: line endings and outer ASCII whitespace; no semantic/fuzzy equivalence. The fingerprint binds model and tokenizer digests, dependency versions and decoding configuration. Context remains in identity for invalidation, but the provider explicitly reports `context_used=false`; no history is passed to this model.

Reject empty input, more than 8 KiB UTF-8 or more than 256 SentencePiece tokens. Translate one whole observation, one hypothesis, CPU only, two intra-op threads and one inter-op worker. Initial decoding baseline: beam size 2, `replace_unknowns=true`, length penalty 0.2, `max_input_length=0`, maximum decoding length 512. The zero input setting disables CTranslate2's otherwise silent truncation after the adapter has checked the bound. Reject output reaching 512 tokens or exceeding 16 KiB UTF-8 as incomplete; never display it as a successful full translation. Respect a package target-prefix only when declared in metadata and handled by the verified tokenizer contract.

One owned subprocess per request is acceptable for the first measured baseline. It owns all model/tokenizer objects and is launched without a shell. Supervise it off the Tk thread, with a 60-second launch-to-exit deadline and at most 64 KiB stdout plus 64 KiB stderr. Drain pipes concurrently and terminate only that owned process/job on cancellation, timeout, overflow or shutdown. Windows Job ownership must be established before inference starts; do not claim hard cancellation from a thread flag. No automatic retries or fallback to prepared output. If the implementation uses a persistent process instead, preserve these bounds per request and kill/recreate it on cancellation; measure startup and inference separately before claiming a latency benefit.

At most one request is active. Reject a second launch while active or cancel the old owned request before starting its replacement; do not accumulate work. The UI thread alone owns widgets, confirmation and result acceptance. Worker completion is immutable and applied only when every identity field still matches. Editing, navigation, scene reset, changed frame, provider replacement, source reload and close invalidate immediately and clear the visible translation. Late success is discarded. Keep prepared examples visibly separate from `local_model` results. Report safe status codes and timings to logs, never raw dialogue, output or raw process diagnostics.

## Continuous supplied-video increment

Reuse the libVLC bridge and existing bounded OCR provider on one continuous 30-second interval of the supplied local file, with one decoder lifetime and monotonic observation sequence. Sampling/OCR cadence is explicit and bounded; approximate media positions remain approximate, not original frame PTS. The exporter or session producer emits frame-bound provisional observations as they arrive rather than treating six fixed seeks as continuous playback. Bound the visible pending queue (initial maximum 12); report skipped/evicted observations and decode/OCR failures. Never claim complete subtitle recall from this queue.

The selected image/editor remains stable while new observations arrive. New observations are unconfirmed, including apparently correct OCR; they cannot automatically invoke translation. Explicit confirmation triggers the real provider. Empty observations remain empty/error evidence, not accepted subtitles. Keep raw OCR separate from edits and assistant-reviewed corrections. The existing prepared six-observation session remains a historical fixture rather than silently acquiring newly inferred provenance.

TV gameplay and PS5 controller continuity remain blocking feasibility requirements for live deployment. File playback establishes neither. Do not infer that a second account resolves those requirements or launch/change PS5 sessions in this increment.

## Acceptance and ADR recommendation

1. Run actual local inference on an invented English sentence absent from the prepared bundle and on a bounded set of confirmed sample sources; retain private outputs and report success/failure and measured timing. Do not substitute authored output or count an import as inference.
2. Exercise arbitrary edits through the real UI confirmation action. Verify edits and navigation invalidate running work, deadlines terminate owned children, stale completions cannot populate the panel, and failures never reveal previous output as current.
3. Record at least one continuous 30-second supplied-video run with frame/observation counts, approximate position range, queue losses and clean shutdown. Provisional observations must remain untranslated until confirmed.
4. Review Turkish meaning separately, especially names, numbers, negation and tone. Runtime success is not translation-quality acceptance; document bad output unchanged before proposing improvements.

Recommend a later accepted ADR only after model supply, arbitrary-input inference and the lifetime checks pass. Keep the process isolation, exact revision binding and context-free label as settled constraints for that ADR. Persistent-worker optimization and a genuinely context-aware model require measured justification; no additional research milestone is needed before attempting this bounded baseline.

## Primary references

- [Official Argos package index](https://raw.githubusercontent.com/argosopentech/argospm-index/main/index.json) and [index licensing statement](https://github.com/argosopentech/argospm-index/blob/main/README.md).
- [Argos translation implementation](https://github.com/argosopentech/argos-translate/blob/master/argostranslate/translate.py), [tokenizer implementation](https://github.com/argosopentech/argos-translate/blob/master/argostranslate/tokenizer.py), and [software license](https://github.com/argosopentech/argos-translate/blob/master/LICENSE). Current source documents behavior; it is not proof that the older package uses every current option.
- [CTranslate2 4.9.0 distribution](https://pypi.org/project/ctranslate2/4.9.0/) and [Translator API](https://opennmt.net/CTranslate2/python/ctranslate2.Translator.html).
- [SentencePiece 0.2.3 distribution](https://pypi.org/project/sentencepiece/0.2.3/).
