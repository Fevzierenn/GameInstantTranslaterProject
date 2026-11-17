# Video source review and local translation

This tool reviews explicit local exports from `video_review_export`. The panel uses the existing Python standard library and Tk. With explicit `--provider-config`, confirmation invokes the isolated local model; without it, Turkish comes only from exact assistant-authored prepared entries. Neither mode uploads media or dialogue. This is offline development evidence, not live PS5 translation or measured recognition accuracy. See [actual runtime results](translation-runtime-result.md).

## Current DeepL Developer mode

DeepL is the next user-authorized candidate. Integration is offline-tested; there are no real DeepL output/latency/quality results yet. Gemini remains disabled. The existing private `build/translation-context/deepl.json` configuration requires a user-entered credential and Developer trial confirmation before use.

Create API access through [DeepL Developer](https://www.deepl.com/en/developers), verify the one-time total 1,000,000-character free trial is available without a paid upgrade, then enter the key only in the masked local window:

```powershell
C:/Python314/python.exe tools/setup-deepl-api.py --config D:/GameInstantTranslaterProject/build/translation-context/deepl.json
```

Never paste credentials in chat or command arguments. The helper does not make an API call or display an existing key. It saves ignored plaintext with inherited local ACLs after manual confirmation; it does not verify billing via the API.

After setup, the current reviewed-source session can use DeepL:

```powershell
C:/Python314/python.exe tools/translation_review.py --manifest build/translation-prototype/gta-arguing-20261113/manifest.json --translations build/translation-prototype/gta-arguing-20261113/prepared-translations.local.json --provider-config D:/GameInstantTranslaterProject/build/translation-context/deepl.json
```

Only explicit source confirmation sends the current English and bounded earlier-confirmed English history (last four when context is on). Prepared Turkish is never a fallback. The request uses the configured host (`api-free.deepl.com` for a `:fx` free key; the Developer `api.deepl.com` host returned 403 for it), EN to TR and a configurable `quality_optimized`/`latency_optimized` model; actual returned model type and duration are shown separately.

Context is a user setting: add `--context off` (or set `"context": "off"` in `deepl.json`) to send no earlier history; the default `on` keeps the last four confirmed lines. The panel title shows **Bağlam açık / kapalı**, and the launcher accepts `-Context on|off`. A persistent warm worker keeps one Job-contained process at a 2.5-second per-request deadline (~250 ms median), with no redirect, host/model or paid fallback. Errors clear Turkish, preserve navigation and allow a fresh explicit confirmation. Review the [DeepL evidence boundary and context A/B result](deepl-provider.md) before claiming any quality or speed result.

## Historical Gemini context-provider mode (disabled)

Gemini was explicitly disabled by the user due observed latency/interruption. Do not run the commands in this historical section or remove its disabled marker without explicit reauthorization. Retained configuration/credentials/results are historical; DeepL uses a separate credential and adapter. The old free-API experiment used `build/translation-context/gemini.json`.

Launch the current reviewed-source session:

```powershell
C:/Python314/python.exe tools/translation_review.py --manifest build/translation-prototype/gta-arguing-20261113/manifest.json --translations build/translation-prototype/gta-arguing-20261113/prepared-translations.local.json --provider-config D:/GameInstantTranslaterProject/build/translation-context/gemini.json
```

Or use the private `build/translation-context/open-gemini-review.cmd`. The window is titled **Gemini API · Onaylı bağlam desteklenir — video denemesi**. Opening it does not invoke the API. Review English, explicitly confirm, and inspect the actual model output. Earlier explicitly confirmed English observations from the same scene may supply bounded context; provisional OCR and prepared Turkish are never sent as history. The result label shows actual context usage and measured request duration. Service/quota failures clear the result; no automatic retry, paid/model fallback or prepared substitution occurs.

The partial measured comparison, unchanged outputs and unstarted cases are in the private `build/translation-context/comparison-review.local.html`; see [evidence and limits](context-translation-comparison.md). Only three Gemini outputs succeeded before a service error; this is not quality acceptance or sustained service evidence. The private local Qwen server was stopped after its failed comparison. Its configuration is retained for a separately declared future experiment, not silently restarted by the panel.

## Historical Argos model mode (quality rejected)

Use the verified private configuration and historical reviewed sample session:

```powershell
C:/Python314/python.exe tools/translation_review.py --manifest build/translation-prototype/gta-arguing-20261113/manifest.json --translations build/translation-prototype/gta-arguing-20261113/prepared-translations.local.json --provider-config D:/GameInstantTranslaterProject/build/translation-runtime/provider-config.local.json
```

The historical mode uses the title **Yerel model · Bağlam kullanılmaz — video denemesi**. Inspect/correct the English and press **Metni onayla ve Türkçeyi göster**. In this mode, that action runs the real local model even for arbitrary edits; imported prepared material can seed reviewed English but is never a translation fallback. Initial confirmation is false. The result label explicitly says that the local model did not use context. Editing, navigation, image changes, restart and closing cancel/invalidate pending work. A model error leaves no old Turkish displayed as current. Measured request times on seven development requests were 1.3–2.4 seconds, but the user subsequently rejected the translation quality. Do not recommend this mode as an accepted translator.

The supplied configuration is private and machine-specific; it selects an existing isolated Python environment and verified model files. Do not fabricate a configuration from the example paths. No installation occurs on panel startup.

## Continuous video mode

The exporter accepts `--continuous --seconds 30 --sample-ms 1000` instead of `--count`/`--interval`, using one decoder lifetime. Keep the same explicit media, engine, ROI and unused output-directory arguments shown below. Once the first observation exists, open the growing session:

```powershell
C:/Python314/python.exe tools/translation_review.py --manifest D:/GameInstantTranslaterProject/build/translation-prototype/NEW_SESSION/manifest.partial.json --follow --provider-config D:/GameInstantTranslaterProject/build/translation-runtime/provider-config.local.json
```

`--follow` is required for continuous sessions, including completed `manifest.json` sessions. It switches atomically published partial/final snapshots, keeps the selected frame/editor stable, and retains at most twelve other pending records. The count reports UI evictions; all producer records remain archived, up to 64. New observations are provisional and do not auto-translate. Blank or erroneous OCR must be reviewed rather than counted as accepted text. Requested times/player reads are approximate, not original PTS.

The verified completed continuous session is `build/translation-prototype/gta-continuous-20261117-native/manifest.json`; it contains raw unreviewed observations. Prefer the historical corrected six-sample session for initial Turkish-quality comparison. Windows launcher equivalents add `-ProviderConfig ABS_CONFIG` and, for continuous sessions, `-Follow`.

## Still export and prepared-only mode

The native exporter requires an explicit local video, existing libVLC DLL and the pinned local Tesseract engine/data. The following example selects six observations at 35, 40, 45, 50, 55 and 60 seconds with the inspected integer-pixel ROI. Replace the example media/libVLC paths with the existing verified absolute local paths; choose a **new nonexistent** session directory directly under `build/translation-prototype/`. The exporter refuses to overwrite an existing session:

```powershell
.\build\debug\video_review_export.exe --run --media "D:/LocalMedia/gta-arguing.mkv" --vlc "C:/Program Files/VideoLAN/VLC/libvlc.dll" --output "D:/GameInstantTranslaterProject/build/translation-prototype/new-review-session" --start 35 --count 6 --interval 5 --roi 230,993,1460,77 --executable "D:/GameInstantTranslaterProject/build/ocr-dependencies/tesseract-5.5.3/tesseract.exe" --tessdata "D:/GameInstantTranslaterProject/build/ocr-dependencies/tesseract-5.5.3/tessdata" --profile baseline
```

`baseline` is the default preparation profile and the profile used for this bounded demonstration. `--profile glyph_mask_v3` explicitly selects that existing alternative; it does not assert improved accuracy. A complete run produces `manifest.json`; a stopped/failed run preserves `manifest.partial.json`, rejected by ordinary still review. Only explicit continuous `--follow` mode accepts a growing partial session. Rendering provides approximate player positions, not original source PTS.

The existing Debug/Release caches already enable the optional native tool. For a fresh configured build, opt in with the existing `COMPANION_BUILD_WINDOWS_OCR=ON` and `COMPANION_BUILD_VIDEO_VALIDATION=ON` CMake options, then build `video_review_export`. No engine/model installation is performed by these switches.

Supply the already installed Python executable and an exported complete manifest. No system execution-policy change is needed:

```powershell
powershell -NoProfile -ExecutionPolicy RemoteSigned -File tools/start-translation-review.ps1 -PythonExecutable C:/Python314/python.exe -Manifest D:/GameInstantTranslaterProject/build/translation-prototype/gta-arguing-20261113/manifest.json -Translations D:/GameInstantTranslaterProject/build/translation-prototype/gta-arguing-20261113/prepared-translations.local.json
```

The launcher uses the adjacent existing `pythonw.exe`, hides its console and displays the requested Tk window. Pass `-ValidateOnly` to validate without opening the panel. Direct CLI equivalents:

```powershell
C:/Python314/python.exe tools/translation_review.py --help
C:/Python314/python.exe tools/translation_review.py --manifest build/translation-prototype/gta-arguing-20261113/manifest.json --translations build/translation-prototype/gta-arguing-20261113/prepared-translations.local.json --validate-only
C:/Python314/python.exe tools/translation_review.py --manifest build/translation-prototype/gta-arguing-20261113/manifest.json --translations build/translation-prototype/gta-arguing-20261113/prepared-translations.local.json
C:/Python314/python.exe tests/translation_review_tests.py
C:/Python314/python.exe tests/translation_review_tk_smoke.py --run
```

The opt-in Tk smoke opens only its own generated synthetic application window. It invokes that application's Tk controls and inspects its widget tree in process, including explicit confirmation, exact prepared Turkish, edit/navigation invalidation, blank samples, recovery, optional details and changed-image fail-closed behavior. It measures the actual fitted image dimensions at 1180x784, 900x740, 761x700 and 760x560, checks sharp synthetic RGB regions and source edges, and resizes back to the original dimensions. Its parent process enforces a 30-second timeout and closes the owned test windows. It uses no desktop automation, screenshot, source video or actual user clicks. Ordinary CTest does not run this interactive smoke.

`--requests PATH` optionally specifies the request export destination. It must be an unused `NAME.request.json` directly inside the manifest's ignored `build/` session directory. Without that flag, the panel opens a local save dialog. Existing files, input filenames and paths outside that directory are rejected.

## Prepared-only review flow

The current window is titled **Altyazı örnek inceleme — güncel görünüm**. A large full-frame preview occupies the left pane; editable English, one confirmation action and read-only Turkish occupy the right. The subtitle strip spans the available width below them. Images resize from retained original RGB pixels on the Tk owner thread after a short debounce, without rereading files or invoking OCR. Nearest-neighbour fitting preserves aspect and keeps the original source edges in view.

The initial sample is the first nonempty seeded English source. Every sample remains reachable with navigation, including reviewed blanks. The initial English is an unconfirmed draft; no Turkish appears until the user explicitly confirms it. An assistant-reviewed correction never supplies user confirmation. A reviewed blank disables the primary action and displays a short blank-observation message.

**Ayrıntıları aç** replaces only the left preview pane with immutable raw OCR, correction provenance, local import/export and session recovery. It preserves the English, Turkish, primary action and full-width subtitle strip. The original frame returns when details close. Raw OCR remains provisional and unchanged, including errors and false positives; it is separate from the English draft. Provenance uses a bounded-height read-only text field rather than enlarging the main status line.

1. Inspect the frame and subtitle strip; correct English as needed.
2. Click **Metni onayla ve Türkçeyi göster**. This single explicit action confirms the current English revision and looks up its exact prepared entry. Otherwise the panel clearly reports that the confirmed text, frame and context have no prepared translation. In prepared-only mode there is no model call or fallback translation.
3. Use **Sonraki / Önceki** to navigate. Each navigation clears confirmation and Turkish. Moving backward removes subsequent context. Previously confirmed earlier observations may supply bounded chronological context.
4. Optional details contain **Örnek oturumunu yeniden başlat**. This explicit recovery action discards in-memory edits and confirmed history, restores the initially loaded prepared bundle and corrections in `scene_1`, and returns to the first nonempty sample, still unconfirmed. The scene-reset API remains available to preparation code but is no longer exposed as an unrecoverable main-panel action.
5. Optional **Onaylı isteği dışa aktar** saves the complete local request. A reviewer may author a matching Turkish entry and use **Hazırlanmış çeviri içe aktar**. Imported bundles replace prepared entries, clear Turkish and do not silently change the current editor or confirm it. Assistant corrections are seeded only at initial session load or explicit session restart.

Any source change immediately invalidates confirmation and hides Turkish. Invalid/oversized edits cannot leave an old confirmation active. Images are hash-checked when selected and again at explicit confirmation. A missing/changed image closes the panel after an error, preventing old visible pixels from authorizing an incorrect observation. Reopen the session only after repairing its local artifacts.

## Input and sidecar contracts

The complete native manifest uses `schema_version: 1`, `status: "complete"`, `media.sha256` and 1–12 `samples`. Each sample contains `id`, a local `frame_file` P6 PPM basename, `frame_sha256`, integer-pixel `roi` and `ocr: {status, raw_text, profile, ...}`. Requested/player timestamps remain approximate; `source_pts` is not asserted. Frame files are bounded to 32 MiB and 3840x2160, hashed before use and displayed one at a time. ROI must fit the image. Relative escapes and resolved paths outside the session are rejected.

Prepared bundle schema:

```json
{
  "schema_version": 1,
  "manifest_sha256": "<digest(manifest)>",
  "corrections": [
    {
      "sample_id": "sample_001",
      "frame_sha256": "<native frame SHA-256>",
      "raw_ocr_sha256": "<SHA-256 of original raw OCR UTF-8 bytes>",
      "source_text": "Invented synthetic example.",
      "provenance": "Assistant visual review; not user-confirmed"
    }
  ],
  "translations": [
    {
      "binding": "<confirmed request binding>",
      "translation_text": "Uydurma sentetik örnek.",
      "provenance": "Assistant-authored prepared Turkish; independently reviewed context"
    }
  ]
}
```

`corrections` is optional; its source may be empty but provenance cannot. Every translation has nonempty text/provenance and a unique binding. The bundle must match the entire manifest digest, including original OCR and source metadata. Bundle import is atomic. Malformed JSON, duplicate keys, non-finite numbers, invalid Unicode, oversize data and mismatched correction/frame/manifest provenance are rejected. JSON inputs are limited to 2 MiB; English source to 8 KiB UTF-8, Turkish to 16 KiB, correction/translation provenance to 1 KiB and imported translations to 128 entries.

Normalization converts CRLF/CR to LF and trims only outer ASCII whitespace. It preserves case, punctuation, internal spacing and Unicode whitespace. No fuzzy matching, spelling repair or source concatenation occurs.

The request records `source_language: "en"`, `target_language: "tr"`, canonical manifest digest, media/frame hashes, observation ID, scene ID, exact normalized source and original OCR provenance. Assistant correction provenance and whether the user changed that seed are distinct from `confirmation: "explicit_user"`. Context holds only earlier explicitly confirmed whole observations and their provenance, bounded to eight entries and 16 KiB serialized storage. The request contains its context digest and a final `binding` digest of every preceding field. In prepared-only mode imports are synchronous on the Tk owner thread. Model mode adds UUID/session/revision/provider fields to a copied confirmed request and supervised asynchronous completion; the owner-thread controller and image revalidation reject stale results.

`digest(value)` is SHA-256 over UTF-8 JSON with `ensure_ascii=False`, sorted keys and separators `(',', ':')`. A preparation script should import `tools/translation_review.py` and use its state implementation rather than reimplementing identity:

```python
manifest = review.load_manifest(manifest_path)
corrections = review.load_corrections(bundle_path, manifest)
session = review.ReviewSession(manifest, corrections=corrections)
session.navigate(sample_index)
request = session.confirm()  # Preparation only; does not confirm the actual UI session.
entry = {"binding": request["binding"], "translation_text": authored_turkish,
         "provenance": "Assistant-authored prepared translation"}
```

For sequential context, confirm earlier samples in the same preparation state in chronological order. For independent navigation, use a fresh preparation state per sample. Prepared history variants must be authored deliberately; a reset or different correction/context produces a different binding. Preparation is not runtime context-aware inference.

## Privacy and validation limits

Keep media, frames, OCR, corrected source, requests and translations inside ignored local `build/translation-prototype/` sessions. The tool prints only sanitized startup/validation status, never source text or raw parser/child diagnostics. Engineering tests use only generated PPM images and invented dialogue. Passing tests proves bounded parsing, provenance matching and state invalidation; it does not measure real OCR, Turkish quality, event recall, provider throughput or PS5/controller continuity.
