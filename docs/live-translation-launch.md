# Live Launcher Translation Options

Date: 2026-11-19. Status: launcher support complete and covered by offline tests; the real DeepL path has passed offline `-ValidateOnly` against the private configuration but has NOT run live. A user-confirmed game target is still required before any live translation claim. OCR-only launches behave exactly as before this option existed.

## One-command launch

From an interactive user PowerShell with the game already open in Chiaki (see [runtime contract](local-ocr-runtime.md)):

```powershell
# OCR + real DeepL bridge (English -> Turkish through the private config)
powershell -NoProfile -File tools/start-live-ocr.ps1 -TranslationEngine deepl

# OCR + scripted fake provider (UI fixture only; synthetic replies, never real quality)
powershell -NoProfile -File tools/start-live-ocr.ps1 -TranslationEngine simulated

# OCR only (default; byte-identical to the pre-translation launcher behavior)
powershell -NoProfile -File tools/start-live-ocr.ps1
```

`-TranslationEngine deepl` defaults `-DeeplConfig` to the private `build\translation-context\deepl.json`. Pass `-DeeplConfig <absolute path>` to select a different private configuration. Add `-OcrEngine local`, `-TargetProcessId <id>` or `-TargetWindowHandle <hwnd>` exactly as before; the OCR engine choice and the translation engine choice are independent.

## What the launcher validates

The launcher pre-validates and fails fast with an error naming the offending item before any window, capture or API call:

- The DeepL config exists, is readable, parses as JSON, is an absolute local drive path, and carries the frozen worker schema (`schema_version` 1, `provider_kind` `deepl`, plus the required `endpoint`, `model_type`, `key_file`, `developer_trial_confirmed` fields).
- `context` is `on` or `off` when present (absent means `on`, mirroring the worker default). The mode is passed to the app as `--deepl-context on|off` so the UI label matches the real configuration; a launch is bound to one mode.
- `python_executable` comes from the config (never hardcoded), and must be an absolute local path that exists. The repo worker `tools\deepl_translation_worker.py` must exist.
- The offline fingerprint query (below) must succeed and return exactly 64 lowercase hex characters.

The app's own four-path/fingerprint/context validation remains the final authority for malformed input; the launcher does not replace it.

## Offline fingerprint step

Before launch or `-ValidateOnly`, the launcher runs the config's own `python_executable` with a one-line query that imports the repository worker module and prints `fingerprint(load_config(<absolute config path>))`. This step makes no network call and never reads the credential file; `load_config` re-enforces the frozen schema inside the worker. The result is passed to the app as `--deepl-fingerprint`, mapping the launch onto the app's five flags:

```
--deepl-python <config python>  --deepl-bootstrap <repo worker>  --deepl-config <private config>
--deepl-fingerprint <64 hex>     --deepl-context <on|off>
```

A fingerprint query failure surfaces only the worker's allowlisted safe reason (for example `developer_trial_required`); raw tracebacks are discarded.

## Credential policy

The API key stays in its ignored file under `build\translation-context\credentials\` and is read only by the owned child ([policy](deepl-provider.md)). The launcher passes only the config path; the key never appears on a command line, in launcher output, in logs or in tracked files. Launcher output prints at most the allowlisted identity lines mirroring the app's style: provider kind, context mode and the fingerprint prefix.

## Validation switches

- `-ValidateOnly` checks all prerequisites without launching: the existing OCR checks are unchanged, and the translation options add the DeepL checks above. Example output for a passing DeepL setup:
  ```
  Live OCR prerequisites: PASS (tesseract). No process launched or game captured.
  DeepL translation prerequisites: PASS. No window opened, capture started or API called.
  translation_provider=deepl context=on fingerprint_prefix=0123abcd offline_query=passed quality=unverified
  ```
- `-PrintArguments` is the offline test seam: it validates everything above and prints the exact `regions_debug` engine argument plan as JSON (`--pid`/`--hwnd` are derived from the confirmed target at launch and never appear). If both switches are given, `-ValidateOnly` wins.

## Viewer timing

Pass `-MeasureTranslation` with `-TranslationEngine simulated` or `-TranslationEngine deepl` to enable the viewer's `--measure-translation` flag. The launcher prints the private stdout log path. Close the viewer normally to flush the measurements. To exercise the same schema offline with a generated source, fake providers and an injected clock, run:

```powershell
.\build\release\regions_debug.exe --self-test --run --measure-translation
```

The `viewer_timing_v1` CSV rows contain only event names, local numerical identities, timestamps and outcome codes. Join within one run on session, generation, OCR epoch, sequence and region. Use revision to distinguish edited submissions for the same OCR observation. `acquired_us` comes from the source frame metadata and `observed_us` from the UI's steady clock, relative to the same run origin. Subtract them at `translation_control_set` for acquisition-to-control time.

| Event | Observation point | Status | Detail |
| --- | --- | --- | --- |
| `ocr_poll` | UI receives an OCR completion for region 0 | [OcrStatus](../include/companion/ocr.hpp) ordinal | 1 for nonempty result |
| `translation_submit` | Scheduler returns from the admission call | 1 accepted, 0 rejected | 0 confirmed, 1 automatic |
| `translation_skip` | Automatic admission fails the viewer's eligibility check | 0 empty, 1 below minimum, 2 above maximum, 3 outside the age window | 0 |
| `translation_poll` | UI receives a translation completion | [TranslationStatus](../include/companion/translation.hpp) ordinal | Bit 0 cache, bit 1 nonempty |
| `translation_control_set` | A nonempty result is successfully written to the visible Windows control | 0 | 1 cache |

The scope line labels the fixture, generated source or game path and tells whether replies are simulated. Keep cached results separate in provider-related comparisons. Repeated identical submissions can share an identity, so use per-submit intervals only where the attribution is unambiguous. The discarded completion count is aggregate. Replaced pending requests, successful results that produce no visible write, and frames without an OCR completion require additional coverage accounting. Display writes are UI handoffs. Panel paint, monitor presentation, worker-ready times and console/network delay are outside these intervals. The viewer buffers up to 16,384 events. A nonzero dropped count indicates an incomplete trace.

Summarize one closed run at a time with the offline `tools/replay_timing_report.py`:

```powershell
python tools/replay_timing_report.py <viewer-stdout-log>
```

The reader accepts UTF-8 and BOM-marked UTF-16, including output saved by Windows PowerShell. The JSON separates empty OCR, failures, eligibility skips, accepted submissions, completion statuses and control writes. It reports nearest-rank timing in microseconds for cached and noncached outcomes. Submit-to-poll timing uses identities with exactly one accepted submit and one completion sharing an acquisition timestamp. Ambiguous, unmatched and reversed pairs and conflicting acquisition timestamps remain explicit. Missing footer counters stay unknown, and a trace with drops reports `complete: false`. Source coverage and meaning require independent annotations.

## Tests

`tests/start_live_ocr_tests.py` (offline only: no window, no capture, no network, no real key) covers the OCR-only default/explicit-none output, the local-engine output, simulated validation, DeepL validation with a synthetic temp config (context on and off, fingerprint verified against the real worker logic imported in-process), the wrong-configuration errors (missing config, invalid JSON, missing/relative/absent python path, bad context value, fingerprint query failure with the allowlisted worker reason), the exact five-flag argument mapping, and that the OCR-only argument plan is unchanged. Cases needing the built viewer or pinned Tesseract files skip with an explicit reason when those private artifacts are absent; the wrong-configuration cases need no artifacts and always run.

## Limits

No live capture, PS5 session or network request occurred in this work. The DeepL bridge behind these flags has passed fake-worker and offline validation only; end-to-end behavior, translation quality and latency await the integrated trial on a user-confirmed game target. The launcher never opens Chiaki, never closes a duplicate viewer automatically, and performs no engine fallback.
