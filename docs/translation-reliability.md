# Translation Reliability Follow-up

**Current disposition: Gemini disabled by explicit user request on2026-11-17.** No further Gemini calls/retries are authorized. A fixed local disable marker blocks configuration, new requests and HTTP before credential reads; private launchers are disabled. Retain all measurements below as historical evidence. No external account/key revocation was performed.

Status: 2026-11-17. The user reports that the first three actual Gemini translations were good, but interruption on the fourth is unacceptable during gameplay. This is positive user feedback on three exposed outputs, not general quality acceptance. The source/provider comparison remains incomplete.

## Separate diagnosis

The original single-attempt comparison remains unchanged: three outputs, one HTTP5xx failure and five unstarted cases. A separately labelled diagnosis submitted the identical fourth source with its identical three earlier confirmed sources. It returned an actual translation after 12,746 ms (remote-call time 12,363 ms), with owned-process assignment and cleanup verified. Model version was `gemini-3.1-flash-lite`.

This success argues against a deterministic content block on that input. It does not establish why the original request failed or rule out every content-dependent behavior. Neither one 5xx response nor variable latency proves model bias. The 12.746-second wait is poor gameplay latency even though the text eventually translated. The unchanged diagnostic output is private and separately labelled in the comparison report, never mixed into the stopped denominator.

## Explicit runtime policy v2

The old/default `single_attempt_v1` behavior and fingerprint remain unchanged. A new optional Gemini configuration uses `runtime_policy: transient_retry_v2` and a distinct fingerprint:

- At most two total attempts, only for HTTP500/502/503/504, connection failure or network timeout. Explicit quota/auth API statuses deny retry even if the HTTP status is 5xx.
- No retry for quota/429, authentication/authorization, other client errors, safety blocks, refusal, malformed output or truncation. There is no model/provider/paid fallback or prepared-result substitution.
- The same immutable source, historical context, system instruction, model and decoding are submitted both times. No later OCR/history revision enters a retry.
- A 3.5-second socket/cooperative deadline policy per attempt, 250 ms between attempts and an 8-second enclosing Windows Job execution cap. Blocking DNS or slow headers mean the 3.5-second per-attempt wall-clock is not a hard guarantee; the parent Job provides the overall execution bound. Verified termination/cleanup can add completion overhead.
- Edit/navigation/reset/close invalidate acceptance and terminate the owned client, including during backoff. A remote operation may continue after client termination; retry after timeout may create a second remote generation.

Safe telemetry records attempt count, durations and transport statuses, optional numeric HTTP status, allowlisted API status and safety reason. Raw response bodies/messages, headers, credentials and dialogue are not logged. The UI explains quota/auth/safety/network/service failures in Turkish; an exhausted request clears Turkish but leaves navigation and a new explicit confirmation usable. Late retry results cannot replace a newer observation. There is no growing request queue.

## Actual v2 acceptance

One new, separately recorded v2 request used the same exposed fourth source and historical context. Both attempts returned `request_timeout`, measured at 3,501 and 3,502 ms. Overall request completion took 7,524 ms, including backoff/client supervision; Job assignment and cleanup verified. No output was returned. The runtime stopped within its declared policy rather than waiting indefinitely, but it did **not** recover translation delivery in this actual request.

Private evidence: `build/translation-context/gemini-fourth-single-diagnostic.local.json` and `gemini-fourth-v2-acceptance.local.json`. The prior nine-case comparison files remain separate. No unstarted reserve was completed. No prompt tuning, deadline increase or hidden fallback occurred.

## Decision and validation

The demonstrated free Gemini path is not accepted as the sole gameplay provider: the user likes the three outputs, while the observed error and tail-latency behavior fail the desired continuity. Bounded retry improves failure handling; it cannot guarantee delivery or remove upstream outages. Context-aware provider choice remains open.

DeepL is the recommended next independent API comparison, not an established more reliable winner. Its official current API Developer plan offers a one-time total 1,000,000-character free allowance, which does not reset. Legacy API Free is no longer available to new subscriptions. No DeepL account, credential, integration or request has been created by this follow-up. The user must choose/create the appropriate trial before a real comparison. See [current plans](https://support.deepl.com/hc/en-us/articles/360021200939-DeepL-API-plans) and [context API](https://developers.deepl.com/api-reference/translate/request-translation).

Sol implementation/independent review and Astra architecture routing were used; not independent runtime attestation. Context tests 26, panel state tests 29 and app-owned Tk 135 assertions passed in implementation verification. Tests cover immutable retry bodies, eligible failures, quota/auth/safety deny rules, deadlines, cancellation, fourth-request failure followed by a fresh fifth request, and stale retry completion rejection. Synthetic retry success is not claimed as actual API recovery. No PS5, commit or push in this follow-up.
