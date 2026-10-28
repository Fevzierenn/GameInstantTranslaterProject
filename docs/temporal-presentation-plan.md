# First Temporal Subtitle Presentation

Status: implementation contract, 2026-10-28; validation pending. Refines the proposed temporal paragraph of [ADR 0006](adr/0006-subtitle-admission-and-quality.md). Requested architecture routing: `gpt-6-astra`; independent runtime model identity is unavailable. This document is not implementation or accuracy evidence.

## Boundary and API

Add a portable, single-owner-thread `SubtitlePresentation` beside `OcrScheduler`. Consume only scheduler-accepted `OcrResult` completions. Keep provider identity, normalization, worker queues, image budgets and cancellation in the existing scheduler. No Windows/UI types, dependencies, images or translation integration belong here.

Suggested controls: `configure(session, generation, ocr_epoch, region_count)`, `reset()`, `consume(const OcrResult&)`, and `region_state(region_index)`. Inject a monotonic `now` function; default display TTL is 1500 ms. Configure at most three regions. Reset clears all state and disables consumption until explicitly configured. All calls and destruction belong to the application owner thread; no additional worker or locking is needed.

Return presentation state `waiting`, `provisional`, `temporal_agreement`, `empty` or `expired`. Expose displayed text identity, acquisition time and expiry separately from latest accepted observation identity, status and acquisition time. A failure or empty result can therefore be the latest observation while older text remains displayed. Never label retained text with the latest observation's sequence or age. `temporal_agreement` means repetition, not OCR confidence, correctness, or confirmed translation input.

## Transition Contract

1. Expire displayed text and its agreement evidence before processing a new observation when `now >= displayed_acquired_at + display_ttl`. Use existing saturated time arithmetic. Observation/snapshot polling expires text even without incoming frames; expiration is not successful empty recognition.
2. Accept only the configured session, generation, OCR epoch and region, and monotonically newer sequences. Duplicate/stale completions do not vote, refresh TTL or change latest observation metadata. Existing scheduler timestamp validation remains authoritative; presentation must not manufacture agreement from equal/backward acquisition times or revive an expired sample.
3. Every fresh nonempty observation immediately becomes the complete displayed text. Compare exact scheduler-normalized UTF-8: CRLF/CR becomes LF, surrounding ASCII whitespace is trimmed, and case, punctuation, internal spacing and internal line breaks remain significant. Do not add Unicode normalization, token unions, partial-line retention or a longer-string preference.
4. Two consecutive accepted successful nonempty observations with identical complete text establish `temporal_agreement` only if sequences and acquisition times are distinct and increasing and the prior displayed sample has not expired. Both observations must be fresh at consumption; the acquisition gap cannot exceed the display TTL. A/B/A produces three provisional transitions. Equal timestamps cannot contribute a second vote.
5. A first accepted successful empty observation preserves still-fresh displayed text and its original acquisition-based expiry. A second consecutive accepted successful empty observation clears it and reports `empty`. Empty observations never renew displayed freshness. With no existing text, an empty observation may report `empty` immediately; two-empty hysteresis protects existing text only.
6. An accepted failure preserves still-fresh displayed text, changes latest observation status, downgrades retained agreement to `provisional`, and breaks both equal-text and empty streaks. It neither votes empty nor renews TTL. Thus A/failure/A is provisional; empty/failure/empty is not a two-empty clear.
7. Any successful empty observation breaks the nonempty agreement streak and downgrades retained agreement to `provisional`. A/empty/A is provisional. Expiry, reset, source stop/restart, region generation change and OCR epoch change clear streaks. Reconfiguration must not be inferred from an arbitrary arriving completion; an old completion must never switch the configured identity backward.

Retain only one bounded display string per region and constant-size streak/observation metadata; compare the new input against that string before replacement. Use the scheduler-compatible 64 KiB maximum text size, reject over-limit input without retaining it, and document any bounded snapshot copies. No text history or accumulated candidate set is needed. The 20 MiB image ledger remains separate from this bounded text storage.

## Integration and Acceptance

Enable this presentation only for the explicit experimental subtitle path; preserve the baseline stable policy. UI owner code consumes each accepted completion exactly once, refreshes presentation snapshots on its ordinary timer, and clears/configures presentation at the same lifecycle boundaries as OCR. Display separate labels for provisional/repeated text and the latest observation status. Pending jobs are scheduler information and cannot refresh presentation freshness.

Deterministic tests should cover brief text, exact repetition on distinct acquisitions, same-time duplicates, A/B/A, whole two-line changes, one/two empty successes, failures interrupting both streaks, no-frame TTL, equality at expiry, reset/source epoch changes, independent regions, stale sequences, oversize input and safe timestamp boundaries. UI checks must demonstrate retained-text metadata after empty/failure and eventual no-frame expiry. These are infrastructure checks, not PS5 or recognition-quality evidence.

[Verified existing evidence] The prepared profile still fails the white-backplate fixture and has an exposed two-line mismatch; temporal repetition cannot repair or certify either. Frozen recognition baselines/heldouts and profile recipes remain unchanged. Annotated negatives, style comparisons and event recall remain separate promotion gates. TV gameplay/controller continuity remains blocking; this change introduces no capture, account or input changes and does not generalize the tested secondary-account setup.

ADR recommendation: after implementation and verification, update only ADR 0006's temporal status and paragraph to link this contract and recorded results; retain the compatibility default and experimental quality limitations. Do not mark translation readiness or reopen settled engine/account research.
