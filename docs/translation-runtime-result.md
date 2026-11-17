# Local Translation and Continuous Video Result

Checkpoint: 2026-11-17. A genuine local English-to-Turkish provider now runs behind explicit source confirmation, and a continuous supplied-video producer feeds the review panel. This is a development slice, not unattended or live PS5 translation. Turkish fidelity and general OCR quality remain open acceptance gates.

**Subsequent user quality verdict (2026-11-17): REJECTED.** The actual Argos demo produced severe meaning/idiom errors, untranslated words and unnatural Turkish according to the user. Runtime/control tests below do not override that verdict. The earlier liked outputs were assistant-authored prepared translations, not another accepted runtime model. Argos remains historical execution evidence only; a separately authorized free-API/local context-aware comparison is in progress.

## Implemented behavior

`local_translation_provider.py` supervises one shell-free request outside the Tk thread. A suspended child is assigned to its owned Windows Job before resumption; stdout and stderr are drained independently with 64 KiB bounds. Cancellation, overflow, deadline and shutdown terminate owned work. The execution deadline is 60 seconds; bounded termination/cleanup can add time before completion is returned. No paid API, network upload, global installation or existing OCR-environment change is involved.

The worker supports the actual legacy Argos English-to-Turkish 1.5 layout (`model.bin`, `shared_vocabulary.txt`, SentencePiece and metadata). CPU execution uses CTranslate2 4.9.0, SentencePiece 0.2.3, two intra-op threads, one inter-op worker and the pinned decoding options in the design. Model/tokenizer files, dependency pins/wheel digests and decoding bind the provider fingerprint. Requests bind UUID, session, source revision/generation, frame, exact source and context identity. **The model does not consume conversation history:** results explicitly report `context_used=false`.

The panel accepts explicit `--provider-config`; prepared lookup remains a separate mode and is never a provider fallback. Its confirmation action launches actual inference. Editing, navigation, reset and closing invalidate/cancel pending work. Completion must match the current request identity, and the current image is checked again before display. New video observations remain provisional and never invoke translation automatically.

`--follow` consumes atomic continuous snapshots and switches from the partial to complete manifest. It preserves the selected image/editor and holds at most twelve other pending observations; older pending observations are evicted with a visible count, while all producer records stay on disk. The producer archive is bounded to 64 observations. During following, `manifest_sha256` is the initial snapshot/session anchor, not the digest of the latest growing producer document. Exact per-observation identities and immutable prior-record checks remain enforced.

## Existing supply verification

The model and dedicated virtual environment were already present at the start of this increment. Offline verification matched all retained artifact/extracted-file hashes and compared 1,020 installed wheel files byte-for-byte with the retained wheels (excluding generated RECORD). The retained official index contains the exact model link. Python is 3.14.7/cp314, with numpy 2.5.4 and PyYAML 6.0.3; the environment excludes system site packages and has no `.pth` files.

The archive contains 12 entries and 135,000,437 extracted bytes, satisfying the design's 128-entry/1 GiB bounds. The earlier acquisition script permitted 1,000 entries and lacked canonical duplicate/aggregate checks; retrospective inspection verified this actual archive against the stricter bounds rather than claiming the acquisition enforced them. The model digest is locally computed, not publisher-authenticated. README attributions are retained, but the archive has no explicit model license file; no redistribution claim follows. Retained Stanza pickle data is not selected or executed. Private verification: `build/translation-runtime/verified-supply-20261117.json`.

## Actual inference and UI evidence

Nine supervised requests were launched: seven returned model output and two were cancelled through actual UI edit/navigation actions. The seven successful request times were 1,297–2,416 ms, including process startup/import/hash/model work; measured translation calls were 78–486 ms. These few cold offline requests do not establish sustained or live latency.

One invented sentence absent from the prepared bundle and five historical assistant-reviewed subtitle sources produced actual model output, retained privately with request/result identities. The blank observation was excluded. Programmatic confirmation in this acceptance harness is not end-user confirmation, a fresh source transcription, or evidence of OCR accuracy. A separate actual-provider app-owned Tk run exercised an arbitrary edit through the real primary callback, displayed model output, then cancelled owned work on edit and navigation: ten checks passed, with Job assignment and cleanup verified for all three requests. Its successful request took 1,297 ms; cancelled requests returned in 18 and 11 ms. This was application-owned widget testing, not desktop screenshot acceptance.

Runtime output alone does not establish correct Turkish meaning. No bilingual quality score or contextual capability is claimed; preserved outputs require separate review for omissions, negation, names, numbers and tone. Private records are under `build/translation-runtime/`; they are not committed or printed to orchestration logs.

## Actual continuous supplied-video evidence

One initial attempt failed at decoder setup before frames/OCR because forward slashes were passed to restricted `LoadLibraryExW` loading. A direct loader probe isolated the cause: the same installed VLC 3.0.8 DLL loads with native separators. The exporter now normalizes the DLL path. The failed partial session remains preserved separately.

A new session used native paths and one decoder lifetime over the requested 35–65 second interval, baseline OCR, 1920x1080 output, fixed ROI `(230,993,1460,77)` and a 1,000 ms sampling cadence. Result:

- 1,801 frame callbacks; 30 sampled/submitted/completed observations; 1,771 callbacks skipped by the declared cadence.
- All 30 OCR statuses were success; zero producer replacements, drops, errors or remaining work. This is not a source-correctness or complete-subtitle-recall score.
- Approximate player reads span 34,990–63,867 ms; original frame PTS remains unknown. OCR submission-to-completion times span 235.456–1,705.024 ms.
- The actual growing panel ingested all 30 observations while preserving an unconfirmed edited selection. It retained the selection plus twelve pending records and counted seventeen UI evictions. All 30 records remain in the private archive; no observation auto-triggered translation.
- The harness checked selection, draft, provisional state, queue bounds and monotonic receipt repeatedly (661 checks), with no failure. The enclosing owned Job completed and cleanup was verified; overall harness elapsed 32.314 seconds.

Private session: `build/translation-prototype/gta-continuous-20261117-native/`. Manifest SHA-256: `67c03cc9611998618727bd4c020fde407d567c6ad2dab269c2a554bd8ece8455`. Executed Release binary SHA-256: `42b211617e0968cc25fc675567524762593c98b1f6d9d7419979a8c169af6cdd`, built before the subsequent DLL-separator normalization; no frozen-final-binary claim. The portable core and private decoder bridge were unchanged. Historical six-sample prepared bundle SHA-256 remains `940c45ddb9619a0ba822fe7276f3f107a29f773c6f4a621b01a92270354f215f`.

## Validation

Debug and Release full CTest passed 65/65 each before the final CMake/path-normalization follow-up. Final Debug/Release rebuilds and 21 focused CTest entries each passed, including the new provider suite and six continuous-CLI rejection cases. Provider tests contain 11 checks, with actual Windows Job assignment, stdin/independent pipe drains, overflow, deadline and two-process cancellation/cleanup fixtures. Headless panel tests passed 26/26; synthetic app-owned Tk checks passed 117 assertions, including changed pixels during an active request, actual callbacks and bounded growing ingestion. No rebuilt exporter warnings remained. These synthetic/process tests supplement, rather than replace, the actual model and video evidence above.

## Limits and next acceptance

The genuine provider and continuous observation delivery are implemented. Recognition fidelity, Turkish quality, whole-video event recall, unattended translation and PS5/controller continuity remain separate gates. First review model-produced Turkish on the existing reviewed sources and arbitrary edits; preserve bad outputs unchanged before proposing improvements. A context-aware model needs its own concrete decision and evidence. Confirm the live game target before a later PS5 run.

Architecture assurance used requested/configured Astra; implementation and independent source review used Sol. Routing is not independent runtime model attestation. No commit or push is part of this increment.
