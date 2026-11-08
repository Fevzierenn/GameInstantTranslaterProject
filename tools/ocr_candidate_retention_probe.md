# Exposed Retention Text-Only Probe

`ocr_candidate_retention_probe.py` prepares and scores retained natural stills,
exposed synthetic cases and the unchanged generated UI fixture. It does not
perform inference, start a process, capture, install, access the network or change
the frozen candidate. This is an exposed diagnostic, never fresh validation or
runtime/translation readiness evidence.

## Preparation and review

The CLI inventory is `DEFAULT_GROUPS`: both overlapping natural manifests, the
development and formerly sealed synthetic manifests, and the frozen generated UI
PGM/reference. Manifest identities are pinned in the tool. Every available case
is included; ambiguous annotations stop preparation. Historical prepared-route
numeric rows are bound by manifest hash, row count, row index and original ROI
PGM hash. A successful historical row must have boolean exactness. Missing or
failed historical exactness remains unavailable; the generated UI freeze has no
historical numeric exactness and is explicitly unavailable.

All data artifacts must resolve under ignored `build/`. Preparation uses an
exclusive new directory; reports also use exclusive creation. Source images,
references and original ROI coordinates remain unchanged. The unique key is
the generated ROI PGM SHA-256 plus the **original reference byte SHA-256**.
Normalized reference hashes are also recorded for scoring integrity, but do not
merge byte-distinct references. Identical ROIs with conflicting normalized
references are rejected. Every occurrence retains its original group/split/
exposure and prior status, including membership in overlapping groups.

Jobs are grouped by ROI dimensions. Each job contains only a numeric index,
the ROI path/hash and `oracle_images=[]`; no reference, case label, expected
geometry or historical status is sent to the provider. Preparation freezes
bundle hashes, occurrence-to-unique-to-job mappings, source/helper hashes and
the exact unchanged backend configuration hash
`a7e061f0ad0b35e9db1d712a313ffd20a100ba6d2fd512a21e96a9d45e81a3ee`.

```powershell
python tools/ocr_candidate_retention_probe.py prepare --output build/retention-review
python tools/ocr_candidate_retention_probe.py inspect --preparation build/retention-review/preparation.json
```

Before any separately authorized provider run, review and retain the preparation
hash, inventory totals and all bundle hashes, then run `inspect`. It reloads the
original sources/history, verifies tool/config/source hashes, recomputes all ROIs
and reference bindings, checks deduplication and group memberships, and validates
every reference-free bundle schema, complete job coverage and PGM bytes/size.
`inspect` invokes no provider. An inspect pass is an artifact check, not a
measurement of inference quality or actual process containment.

## Scoring and failure semantics

Pass one independently produced prediction artifact per frozen bundle using
repeated `--predictions`. Scoring repeats preparation validation and requires
exact backend/config/model/Tesseract provenance claims. Duplicate, unexpected or
missing bundle artifacts stop scoring; absent/malformed telemetry also stops
scoring. These conditions must be recorded by the execution owner, not replaced
by invented observations or resource evidence.

```powershell
python tools/ocr_candidate_retention_probe.py score --preparation build/retention-review/preparation.json --predictions build/retention-predictions/000.json --output build/retention-report.json
python tests/ocr_candidate_retention_probe_tests.py
```

An omitted case row **within an otherwise complete prediction/telemetry bundle**
counts as `missing_observation`, with the supervisor failure status when available
or `backend_error` when the supervisor claims success; it never becomes an empty
negative or exact observation. Explicit timeout/resource/unsupported/cancelled/
backend errors likewise remain failed and unscored. Full positive/negative case
denominators and failed-reference character/word counts remain visible. CER/WER
are explicitly labelled as successful-positive-only, alongside full reference
denominators and unscored reference sizes. No failed text is fabricated for edit
distance. Missing route arrays in a nominally successful row are invalid output,
not a successful empty route.

Successful rows must bind the exact ROI hash, candidate boxes/order/scores and
empty oracle route. Whole-observation scoring joins line arrays in emitted order
with LF and uses unchanged `subtitle_quality.measure` semantics: normalize CRLF/
CR to LF and strip only outer ASCII whitespace. Internal spaces, line order,
punctuation and word multiplicity remain significant. The learned detected route
and inseparable detected Tesseract control are reported separately. Geometry and
oracle evaluation remain null/not evaluated: independent annotations unavailable.
An empty oracle list on a positive does not declare zero reference lines.

Telemetry claims require finite nonnegative elapsed time, nonnegative integer
peak committed bytes, the fixed 512 MiB/two-process limits and matching indices.
Row and supervisor status must agree, except a successful supervisor payload may
be converted by the frozen adapter to `backend_error` during parsing. Successful
rows additionally require assignment before resume, verified cleanup, zero worker
exit, natural exit before cleanup, no limit/overflow notifications, peak process
observations between one and two, a positive integer cumulative total process
count, and peak committed memory within the cap. Windows `total_job_processes`
counts sequential descendants cumulatively; a total above two does not by itself
violate the two-active-process limit. Wall time includes cleanup/reporting overhead; this tool
does not invent a stricter elapsed-time deadline than the supervisor's execution
contract. Provenance and telemetry are explicitly labelled artifact claims, not
execution attestation. The execution owner retains independent Job evidence.

Every occurrence with historically exact status reports a retention regression
when its new route is nonexact **or unavailable**. Reports separate regressed
occurrences from deduplicated regressed cases. Group/category summaries use
unique membership within each group; overlapping groups must not be added as
independent totals. Unknown historical status is reported separately.

Stdout contains aggregates and fixed error codes only. Reports contain aggregate
numbers and opaque indices/group labels, never references, observations, original
case labels or raw diagnostics. Preparation and prediction artifacts remain
ignored and private. Synthetic tests establish tool behavior only; they are not
learned OCR, PS5, latency or geometry evidence.
