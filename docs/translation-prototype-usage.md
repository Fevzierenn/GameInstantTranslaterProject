# Offline translation review prototype

This tool reviews explicit local exports from `video_review_export`. It uses the existing Python standard library and Tk; it performs no installation, network request, media upload or translation-provider call. Turkish text is assistant-authored prepared material bound to an exact English revision, image, scene and confirmed context. Arbitrary changed English remains unavailable until a matching prepared entry is imported. This is offline development evidence, not live PS5 translation or measured recognition accuracy.

## Launch

The native exporter requires an explicit local video, existing libVLC DLL and the pinned local Tesseract engine/data. The following example selects six observations at 35, 40, 45, 50, 55 and 60 seconds with the inspected integer-pixel ROI. Replace the example media/libVLC paths with the existing verified absolute local paths; choose a **new nonexistent** session directory directly under `build/translation-prototype/`. The exporter refuses to overwrite an existing session:

```powershell
.\build\debug\video_review_export.exe --run --media "D:/LocalMedia/gta-arguing.mkv" --vlc "C:/Program Files/VideoLAN/VLC/libvlc.dll" --output "D:/GameInstantTranslaterProject/build/translation-prototype/new-review-session" --start 35 --count 6 --interval 5 --roi 230,993,1460,77 --executable "D:/GameInstantTranslaterProject/build/ocr-dependencies/tesseract-5.5.3/tesseract.exe" --tessdata "D:/GameInstantTranslaterProject/build/ocr-dependencies/tesseract-5.5.3/tessdata" --profile baseline
```

`baseline` is the default preparation profile and the profile used for this bounded demonstration. `--profile glyph_mask_v3` explicitly selects that existing alternative; it does not assert improved accuracy. A complete run produces `manifest.json`; a stopped/failed run preserves `manifest.partial.json`, which the panel rejects. Rendering provides approximate player positions, not original source PTS.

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

## Review flow

The current window is titled **Altyazı örnek inceleme — güncel görünüm**. A large full-frame preview occupies the left pane; editable English, one confirmation action and read-only Turkish occupy the right. The subtitle strip spans the available width below them. Images resize from retained original RGB pixels on the Tk owner thread after a short debounce, without rereading files or invoking OCR. Nearest-neighbour fitting preserves aspect and keeps the original source edges in view.

The initial sample is the first nonempty seeded English source. Every sample remains reachable with navigation, including reviewed blanks. The initial English is an unconfirmed draft; no Turkish appears until the user explicitly confirms it. An assistant-reviewed correction never supplies user confirmation. A reviewed blank disables the primary action and displays a short blank-observation message.

**Ayrıntıları aç** replaces only the left preview pane with immutable raw OCR, correction provenance, local import/export and session recovery. It preserves the English, Turkish, primary action and full-width subtitle strip. The original frame returns when details close. Raw OCR remains provisional and unchanged, including errors and false positives; it is separate from the English draft. Provenance uses a bounded-height read-only text field rather than enlarging the main status line.

1. Inspect the frame and subtitle strip; correct English as needed.
2. Click **Metni onayla ve Türkçeyi göster**. This single explicit action confirms the current English revision and looks up its exact prepared entry. Otherwise the panel clearly reports that the confirmed text, frame and context have no prepared translation. There is no automatic provider or fallback translation.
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

The request records `source_language: "en"`, `target_language: "tr"`, canonical manifest digest, media/frame hashes, observation ID, scene ID, exact normalized source and original OCR provenance. Assistant correction provenance and whether the user changed that seed are distinct from `confirmation: "explicit_user"`. Context holds only earlier explicitly confirmed whole observations and their provenance, bounded to eight entries and 16 KiB serialized storage. The request contains its context digest and a final `binding` digest of every preceding field. There is no asynchronous provider: all state and widgets remain on the Tk owner thread, so imported results cannot arrive later against a stale revision.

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
