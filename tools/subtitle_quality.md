# Local subtitle still evaluation

This explicit offline tool compares the same fixed grayscale ROI as raw and
native `glyph_union_v2` inputs using the existing pinned English Tesseract engine.
`--preparation-profile glyph_mask_v3` explicitly selects the additional bounded
component-mask experiment; omitting it preserves `glyph_union_v2`.
It performs no capture, media decoding, download, upload, installation or translation.
All manifests, media, references and generated artifacts must resolve under ignored
`build/`. Existing files in a result directory are never overwritten. Keep private
references and manifests out of tracked documentation and command output.

## Build and run

From the repository root, using the existing C++20 compiler (no CMake change):

```powershell
New-Item -ItemType Directory -Force build/subtitle-quality, build/quality-corpus | Out-Null
c++ -std=c++20 -Wall -Wextra -Wpedantic -O0 -g -I include tools/subtitle_quality_prepare.cpp src/core/subtitle_preparation.cpp -o build/subtitle-quality/subtitle_quality_prepare_debug.exe
c++ -std=c++20 -Wall -Wextra -Wpedantic -O2 -DNDEBUG -I include tools/subtitle_quality_prepare.cpp src/core/subtitle_preparation.cpp -o build/quality-corpus/subtitle_quality_prepare.exe
python tests/subtitle_quality_tool_tests.py
$env:COMPANION_QUALITY_PREPARER = (Resolve-Path build/quality-corpus/subtitle_quality_prepare.exe).Path
python tests/subtitle_quality_tool_tests.py
Remove-Item Env:COMPANION_QUALITY_PREPARER
python tools/subtitle_quality.py --manifest build/quality-corpus/manifest-v2.json
python tools/subtitle_quality.py --manifest build/quality-corpus/manifest-v2.json --run --native-preparer build/quality-corpus/subtitle_quality_prepare.exe --output build/quality-corpus/run-001
# Explicit alternative; use a new ignored output directory for every run.
python tools/subtitle_quality.py --manifest build/quality-corpus/manifest-v2.json --run --native-preparer build/quality-corpus/subtitle_quality_prepare.exe --preparation-profile glyph_mask_v3 --output build/source-fidelity/run-001
```

The output directory must be new. Omit `--run` to validate without executing any
engine. Native tests are explicit opt-in through `COMPANION_QUALITY_PREPARER` and
use generated synthetic PGM inputs, never natural media. No test invokes OCR.
Repeat the native tests with the Debug helper path as well as Release.

## Local manifest schema, version 1

Top-level fields:

- `schema_version`: `1`.
- `frozen_at`: nonempty annotation freeze timestamp, recorded before OCR exposure.
- `normalization`: `crlf_cr_to_lf_outer_ascii_whitespace_only_v1`.
- `roi`: integer `[x,y,width,height]` inside the validated 1920x1080 frame.
  The current broader mapped band is `[384,810,1152,141]`; do not truncate to140.
- `cases`: nonempty array, at most1000 entries.

Each case supplies these fields:

| Field | Contract |
| --- | --- |
| `id` | Unique ASCII letters/digits/underscore/hyphen, 1–64 characters |
| `scene_id` | Stable scene identity; adjacent images share a scene |
| `split` | `development` or `prospective` |
| `exposure` | `previously_exposed` for development, `unseen_before_freeze` for prospective |
| `evidence` | `natural_local_video` or `synthetic` |
| `annotation` | `visible`, `negative`, or `ambiguous` |
| `image_path`, `image_sha256` | Manifest-relative validated uncompressed32-bit1920x1080 BMP and frozen SHA256 |
| `reference_path`, `reference_sha256` | UTF8 transcript and hash; negative references must normalize to empty; ambiguous references must both be null |
| `strata` | Nonempty unique array from `one_line`, `two_line`, `bright_on_dark`, `dark_on_light`, `outlined`, `backplate`, `short_event`, `natural_negative`, `other` |
| `timing` | Explicit `null`: still selection has no event duration/source PTS |

Natural negatives require `natural_negative`; other annotations/evidence must not
use that stratum. Two-line references require exactly two normalized lines.
Scene identity and identical image hashes cannot span different splits. This
detects accidental leakage, not dishonest exposure annotations. Do not relabel
previously exposed fixtures as prospective evidence. Prospective describes their
status at the annotation freeze; reruns never restore an untouched holdout.

## Metrics and boundaries

Primary exact matching converts CRLF/CR to LF and removes only outer ASCII
whitespace. Internal spacing, case, punctuation and line breaks remain significant.
CER uses Unicode code points; WER uses case/punctuation-preserving Python Unicode
whitespace tokenization and full Levenshtein edits, including order, repetitions,
and insertions. Aggregate rates divide summed edits by summed reference units.
Rates may exceed1. Empty negatives contribute no CER/WER denominator and report
false positives separately. Ambiguous references are excluded. Failed jobs remain
failures and are excluded from scored-unit rates, with explicit scored counts.
No token overlap or engine confidence is reported.

Console output contains fixed aggregate/group keys and numbers only. The ignored
`metrics.json` also records numeric per-case rows (matched by manifest index),
source-image/recognition-input hashes, manifest/model/engine/native-source/helper
and evaluator hashes, profile settings and elapsed still-job times. No recognized
text, reference text, private file paths or raw engine diagnostics are persisted.
Still job times are neither end-to-end latency nor event timing. No event recall,
short-event duration/coverage, flicker, stale-display metric or PS5 claim follows.

The native helper calls production `find_subtitle_bounds`; `no_candidate` preserves
the full ROI and resource/invalid input fails. It checks a standalone20MiB buffer
bound (raw, scratch and worst-case crop), not the scheduler's shared live ledger.
The helper accepts optional `--profile glyph_union_v2|glyph_mask_v3` after its
input/output paths. Both paths call the production renderer. v3 preserves the
existing localization/grouping bounds and records accepted threshold-connected
pixel membership before grouping reuses component storage. It preserves inverted
original grayscale in those pixels and a fixed one-pixel Chebyshev halo, clipped
to the selected union; other pixels become white. Small interior components passing the same upper-size
and dark-surround rules survive within selected bounds, including one-pixel
punctuation, but never anchor or extend a line. Strictly more than half the pixels
at grayscale180 or above in either the full ROI or the selected union causes
unchanged full-ROI fallback. This is an unsupported-polarity guard, not a detector
or a general completeness guarantee. No scaling, word correction, confidence,
additional engine call or model change occurs. Recorded provenance includes the
explicit preparation profile; a fallback remains original grayscale.
The wrapper validates fixed BMP extent before reading and checks the exact image
bytes again at scoring. Engine runtime/model files must match the existing pinned
manifest. Helper binary/source hashes are provenance, not runtime attestation of
the compiler or loaded DLL identity. Preparer/engine subprocesses have20s timeouts
and bounded stdout/stderr buffers; raw diagnostics are discarded.

Stratum groups overlap and must not be summed. Zero-count strata are explicit
missing coverage, not passed gates. A small same-game still corpus cannot establish
general recognition quality, temporal completeness or translation readiness.
