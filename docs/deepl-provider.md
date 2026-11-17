# DeepL Developer Translation Slice

Status: 2026-11-17 implementation and offline validation complete; real inference awaits the user's DeepL Developer credential and trial confirmation. No DeepL API request, real translation, latency result or Turkish-quality claim exists yet. Gemini remains explicitly disabled; its marker and credential were not changed.

## Authorized direction

The user authorized continuing with DeepL after rejecting Argos quality and Gemini's observed interruption/tail latency. The existing frame/OCR/continuous-video infrastructure is reused without new capture, OCR calls, SDK dependencies, global installation or PS5 work. DeepL is an independent candidate, not a promised reliability or quality winner.

Current official Developer access provides a one-time total 1,000,000-character free allowance, not a recurring monthly allowance. The Developer page advertises no-credit-card signup. The user creates/accepts the account independently and confirms remaining free trial access without a paid upgrade. The application does not technically verify plan/billing state and does not upgrade or change accounts. [Plans](https://support.deepl.com/hc/en-us/articles/360021200939-DeepL-API-plans), [Developer access](https://www.deepl.com/en/developers).

## Frozen adapter

`deepl_translation_worker.py` performs one direct HTTPS POST to `https://api.deepl.com/v2/translate`, with no proxy discovery, redirect, retry, host/model/provider fallback or paid upgrade. Authentication uses `Authorization: DeepL-Auth-Key ...`; the opaque key is read only in the owned child from the fixed ignored DeepL credential file. It cannot select the retained Gemini credential. Header whitespace/control injection is rejected without exposing the key.

The JSON body contains one exact current English source in `text`, `source_lang: EN`, `target_lang: TR`, a separate newline-joined context of at most eight earlier explicitly confirmed original sources, `model_type: quality_optimized`, `split_sentences: nonewlines` and `show_billed_characters: true`. It sends no frames, provisional OCR, inferred speakers, instructions or prior Turkish outputs. The 3,072-byte body bound removes oldest history first; a current source that still cannot fit is rejected, never silently truncated. [Text/context contract](https://developers.deepl.com/api-reference/translate/request-translation).

`quality_optimized` is a requested goal, not a pinned model identity. The returned allowlisted `model_type_used` may be `quality_optimized` or `latency_optimized`; requested and actual values are recorded separately, without a second client request. Missing/unknown model type is a protocol failure in this comparison. No claim of quality-mode serving follows from a latency-mode response. [Current model-type behavior](https://developers.deepl.com/docs/translate/understanding-model-types).

The parent owns a suspended-before-assignment Windows Job, limits translation execution to eight seconds and verifies cleanup afterward. The child uses a six-second cooperative network deadline; DNS/slow-header behavior is ultimately bounded by the parent, and cleanup can add completion overhead. Request/result identity includes exact source/frame/session/revision, requested provider fingerprint and actual sent-context count/digest. Edit/navigation/reset/frame changes/close invalidate acceptance and cancel the owned client; remote execution may continue after disconnect.

The response must contain exactly one bounded nonempty translation. Structured DeepL text is preserved literally; LLM-specific prefix/fence heuristics are not applied to legitimate translated source. Optional `billed_characters` is a validated nonnegative integer. Auth/403, rate/429, quota/456, 5xx, timeout, network, malformed output and unsupported request failures have safe codes/allowlisted metadata. Raw diagnostics, response bodies, dialogue and credentials are not logged. A failure clears the displayed Turkish but does not lock navigation or the next explicit confirmation.

## Local setup and next run

Private configuration: `build/translation-context/deepl.json`. The masked `tools/setup-deepl-api.py --config ABS_CONFIG` window writes only `build/translation-context/credentials/deepl-api-key.local.txt` after manual entry and explicit trial confirmation. Existing keys are never displayed; replacement is explicit. Storage is ignored plaintext with inherited workspace ACLs, not an encrypted vault. No API request occurs during setup. No key belongs in chat, tracked files or command arguments.

The key-entry user-session window was inventoried with title `DeepL API anahtarını yerel kaydet` and ID68724. This verifies presence, not screenshot/content acceptance. At checkpoint, the DeepL credential file is absent and `developer_trial_confirmed=false`.

Private comparison freeze: `build/translation-context/deepl-comparison-freeze.local.json`, SHA-256 `969d787a03bc102cb3f9568001f18e1fa5e381badb1a79480103c0d84c0f07c4`. It reuses the same nine logical sources as the earlier comparison: five exposed historical assistant-reviewed observations and four invented examples, with actual context counts `[0,1,2,3,4,0,0,0,1]`. Offline preparation changed no real account confirmation or credential. Source confirmation in this harness is explicitly programmatic, not new end-user/OCR-correctness evidence.

After the user saves the key/trial confirmation, run `python build/translation-context/compare-deepl.local.py` under the required network execution permissions. The runner permits a single unchanged pass, preserves private raw outputs/request identities and prints only safe counters/timings/model metadata. The first error stops the branch with remaining cases explicitly unstarted. Do not silently retry, tune, change hosts or mix these results into the stopped Gemini/Qwen branches. Judge meaning, idioms, negation, names/numbers and natural Turkish separately from execution success and latency.

## Validation

Coordinator Debug/Release configuration/build and four affected CTest entries each passed: DeepL15, panel30, legacy provider11 and context27 checks (one real Gemini credential fixture deliberately skipped while its disable marker remains). Sol also verified146 app-owned synthetic Tk assertions for DeepL labels/model metadata/context, quota failure, new-request recovery and stale cancellation. Independent Sol source review found no remaining blocker after removing inappropriate LLM output filters. The real-child missing-key fixture overrides only its child test path to a unique absent key and explicitly forbids HTTP; it cannot read the user's eventual real credential or call the API during CTest. No user desktop/media/model input is captured by ordinary tests.

Requested/configured Astra handled architecture and Sol implementation/review; routing is not independent runtime identity attestation. No commit or push in this increment.
