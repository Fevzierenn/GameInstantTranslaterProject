# Context Translation Comparison

**Current disposition: Gemini disabled by explicit user request on2026-11-17.** No further Gemini calls/retries are authorized. A fixed local disable marker blocks configuration, new requests and HTTP before credential reads; private launchers are disabled. Retain all measurements below as historical evidence. No external account/key revocation was performed.

Status: 2026-11-17 user rejected Argos output quality and authorized both a free API and a local candidate, with latency important. The earlier liked Turkish demo was assistant-authored prepared material; no previously accepted runtime model exists to restore. Argos is rejected as a product candidate, with its execution/control evidence preserved separately.

## Frozen candidates

- API: `gemini-3.1-flash-lite` through the official Gemini text endpoint. Official documentation lists free input/output and describes translation/low-latency use. Actual availability and quota depend on the user's project. Only a user-attested billing-unlinked project is permitted for this experiment. This checkbox does not technically verify project billing. No retries, paid fallback, grounding or other billable tools are enabled. Free-tier content may be used by Google to improve products. Only selected English text and earlier confirmed English sources are sent; no frames/media.
- Local: `qwen3:4b`, Q4_K_M, official Ollama manifest SHA-256 `359d7dd4bcdab3d86b87d73ac27966f4dbb9f5efdfcc75d34a8764a09474fae7`. Five content-addressed artifacts total 2,497,293,931 bytes; each downloaded size/hash matched. Model download cap 3 GiB, private experiment storage cap 8 GiB. Existing Ollama 0.13.5 is reused without global installation/configuration. Its owned service listens only on `127.0.0.1:11439` with a private model store, one loaded model, one parallel request and queue limit one. The service has a separate finite lifetime of at most 900 seconds; each translation retains its own 60-second execution deadline plus cleanup.

Hardware evidence: NVIDIA GeForce GTX 1650, 4,096 MiB VRAM and 16,558,170,112 bytes system RAM. This does not establish full GPU fit, Turkish quality or usable latency. Local decoding is fixed at `think=false`, temperature zero, context 4,096 and maximum generation 512. An output reaching the limit is not a successful complete translation.

## Context and identity

Both adapters receive the exact current confirmed source plus at most eight earlier confirmed original English observations from the same scene. Previous model translations, provisional OCR and inferred speakers are excluded. The shared instruction requests only the current Turkish translation, preserving negation, names, numbers, conditions and tone without filling missing words.

The full instruction/messages are limited to 3,072 UTF-8 bytes. Oldest history is removed first; a current source that still does not fit is rejected, never silently truncated. Actual sent history count/digest and the complete request fingerprint are checked on completion in addition to source/frame/session/revision/provider bindings. `context_capable` and actual `context_used` are distinct. Source editing, navigation, reset, frame changes and close invalidate results.

Gemini credentials are entered manually in a masked local dialog, stored only at the fixed ignored private path and read only by the request child. No key is displayed or logged; storage is plaintext with inherited workspace ACLs, not an encrypted vault. Missing credentials, authentication, quota exhaustion, unavailable model, truncated/invalid output and HTTP failures have explicit safe codes. No raw response diagnostics are printed. Cancelling a local HTTP client does not prove that a remote API or persistent Ollama inference stopped; owned local service termination is a separate operation.

## Comparison protocol

Private freeze: `build/translation-context/comparison-freeze.local.json`, SHA-256 `36ac1e8dbd291f926c419d3ddb53bab6ada858180fe4358e061daee6ead22159`. It contains five exposed historical assistant-reviewed sources and four invented unseen examples. Context provenance was completed before either model was called; the earlier preflight hash is not the executed freeze. Each candidate gets one unchanged pass. Errors stop that branch, preserving remaining unstarted cases; there is no silent retry, tuning or output correction.

Quality is evaluated by meaning, omissions/additions, negation/conditions, names/numbers, idioms and natural Turkish; a serious meaning error rejects the candidate. Exact string equality is not a translation-quality metric. First cold load, later request time, server prompt/generation time and user-visible total are recorded separately where available. Passing synthetic/controller/process tests does not establish quality. No live PS5 work follows until quality/workflow acceptance.

## Actual partial results

The local branch launched one request. It returned `backend_error` after 45,329 ms with Job assignment and cleanup verified, and no translation output. The remaining eight cases were not started. A subsequent `/api/ps` query showed the correctly pinned model loaded with context 4,096, size 3,497,206,784 bytes and `size_vram=0`; NVIDIA telemetry was 9 MiB/0% utilization. These observations support CPU placement at that time, not a proven cause of failure, GPU incompatibility or a measured model-load time. The initial generic error does not retrospectively prove a socket timeout. Future actual socket timeouts now return `request_timeout` without changing the 45-second HTTP/60-second execution bounds.

A separately labelled warm diagnostic was considered, but the model had already unloaded at the required preflight, so no second local inference was launched. The owned local service was stopped deliberately after 502.179 seconds; its Job cleanup verified all owned processes were gone. No further local inference, runtime upgrade or GPU setting change was attempted. Local quality and warm latency remain unscored; the failed comparison is preserved unchanged.

The user entered an API key in the masked local dialog and confirmed the billing-unlinked project. The first child rejected the credential locally before HTTP because its token regex excluded punctuation allowed by Google's newer authorization keys. No provider call occurred in that preflight. Validation was corrected to accept opaque printable ASCII tokens while rejecting whitespace/control/header injection; the actual credential was never inspected or printed. The preflight result remains separate. Prompt, model and decoding were unchanged for the technically corrected run.

The real Gemini branch then made four provider requests:

| Frozen case | Status | Total request time | Earlier sources sent |
| --- | --- | ---: | ---: |
| exposed_1 | ok | 1,233 ms | 0 |
| exposed_2 | ok | 974 ms | 1 |
| exposed_3 | ok | 1,282 ms | 2 |
| exposed_4 | provider_unavailable (HTTP 5xx) | 1,528 ms | 3 |

The returned successful `modelVersion` was `gemini-3.1-flash-lite`; all four owned request Jobs had verified assignment and cleanup. The successful median is 1,233 ms, range 974–1,282 ms, on these three cold-client requests only. This is not sustained throughput or game-to-display latency. The fourth service error stopped the branch; five cases were not started, and there was no retry, paid/model fallback or prompt tuning. The complete comparison, fresh reserve and bilingual quality acceptance remain OPEN.

Unmodified successful outputs and exact request/context identities are private in `build/translation-context/gemini-comparison.local.json`; the failed local branch is separate in `ollama-comparison.local.json`. The local-only credential preflight is retained as `gemini-credential-preflight-rejected.local.json`. A readable private report, `comparison-review.local.html`, shows actual outputs/errors and every unstarted case without replacing anything with authored Turkish. Source text and outputs are not printed to orchestration logs. The user should inspect those real outputs before quality promotion.

## Validation and delivery

Debug/Release configuration/build and 22 focused CTest entries each passed before the final UI preflight/credential refinements. Final changed Python checks passed: context protocol/process 21, panel state 28 and opt-in app-owned synthetic Tk 124 assertions. Existing legacy provider checks remain 11 passing. Independent read-only review found no remaining blocker after controlled UI preflight errors and the Unicode output-prefix check were repaired. Tests include header-injection rejection, opaque-key transport through a fake header, safe quota/service errors, exact actual-context binding, truncated/invalid output rejection and public request deadline preservation. Synthetic checks do not supply Turkish-quality evidence.

## Primary sources

- [Gemini Flash-Lite model and translation guidance](https://ai.google.dev/gemini-api/docs/models/gemini-3.1-flash-lite), [pricing](https://ai.google.dev/gemini-api/docs/pricing), [project-dependent rate limits](https://ai.google.dev/gemini-api/docs/rate-limits).
- [Current standard versus authorization key documentation](https://ai.google.dev/gemini-api/docs/api-key).
- [Official Ollama Qwen3 4B distribution](https://ollama.com/library/qwen3:4b), [Qwen model card](https://huggingface.co/Qwen/Qwen3-4B), [Ollama local concurrency/queue controls](https://docs.ollama.com/faq).
- [DeepL context API](https://developers.deepl.com/api-reference/translate/request-translation) remains a possible later comparison if needed; it is not implemented or scored in this two-candidate slice.

Architecture recommendation used configured Astra; implementation and independent review used Sol. Routing is not independent runtime attestation. No commit or push is part of this experiment.
