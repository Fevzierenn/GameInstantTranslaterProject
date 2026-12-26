# Session Handoff

Updated: 2026-12-26. Turkish conversation; English engineering files. This milestone was implemented by Claude Opus 5.6 at the user's direct request; the user handed over technical control of the project. Commits carry no co-author line.

## Current State

Live mode works end to end. On 2026-12-24 the user ran it on a real PS5/Chiaki session (about 7 minutes, 74 stable text events, no error in the log) and reported it as sufficient. No accuracy or delay was measured there. On 2026-12-26 the user again reported having tried it on the PS5, without details; the line history and viewer log on this PC hold only a saved-video run. Everything under Games, Lines and Installer was added after the 2026-12-24 session, and its recorded checks used only saved video and a generated stand-in window.

```powershell
.\starter.cmd                                                  # Home screen (build/release/oyun_ceviri.exe)
powershell -NoProfile -File tools/start-live-ocr.ps1 -Live -ReplayVideo <video> -ReplayStart 60
```

The home screen (`apps/companion_home`) offers the Chiaki game or a saved video (first 60 seconds), shows engine, DeepL quota and Chiaki status, and holds the settings: DeepL key, caption size, caption on/off and reuse of the last game area. It starts `regions_debug --live --home` as a child and reopens when that closes. General settings live in ignored `config/local/app.ini`; the viewer log is `logs/app-viewer.local.log`. `tools/app_setup.py` verifies a new key with DeepL before replacing the saved one. The home-to-viewer-to-home flow passed on the stand-in window with the compiler absent from PATH. Saving a key was tested only against fake replies; the video file dialog was not automated.

From the command line, draw the subtitle area and start. `-Region x,y,w,h` (1920x1080 units) starts at once; the viewer log prints `region=` for reuse. Turkish appears in the viewer and in a click-through caption above the selected area while Chiaki or the viewer is in front.

## Games, Lines and Installer

- The interface is Turkish or English (`language` in `app.ini`, switched on the home screen, passed to the viewer as `--language`). Settings saved before this choice stay Turkish; otherwise the Windows language decides. The translation target is always Turkish.
- Each game has `config/local/profiles/p<N>/`: `name.txt`, `region.txt`, `terms.txt`, `history.tsv`, `memory.tsv`. The first start creates `p1` ("Genel") from the old saved area.
- `TranslationMemory` and `LineHistory` (`line_store.hpp`) write the two TSV files when the viewer gets `--store <directory>`; `tools/line_records.py` reads them and renders the history page. History delay runs from the first read of a new text to its display, so it excludes the wait for that first read. `missed` means the text left before a translation was shown. Text that OCR never read is not recorded.
- `tools/translation_terms.py` protects names with DeepL's ignored XML tags; `name = karşılık` fixes a translation. Terms enter the provider fingerprint through `deepl-live.json`, so other tools keep the plain configuration. Changing a term forgets only remembered lines that contain it.
- Ctrl+Alt+G / Up / Down / Y are registered only while a live game session is open.
- `packaging/` builds a per-user setup with its own Python. A clean PC, the interactive wizard and live use from an installed copy are untested. The setup is unsigned.

## What Was Wrong

- The frozen OCR worker re-hashed every loaded module, DLL and model on each request: about 1.8 s, versus about 40 ms of recognition.
- It had also stopped starting. A `.pyc` file created by Python was missing from its inventory, so 24/24 requests failed on 2026-12-24. Its antivirus DLL pins are equally fragile.
- Each repeated automatic read superseded the running DeepL request, which restarted the provider process. This was hidden while OCR took 2 s.
- Automatic translation skipped sources under 12 bytes and sent no context.

## Live Mode Design

- `tools/ocr_fast_worker.py`, `config/ocr-fast.json`: same PP-OCRv5 models and pipe protocol. Model hashes are checked at startup only. This deliberately replaces the earlier per-request verification rule for this engine. Installed Python packages are not hash-checked.
- `LiveTextGate`: submits text after two agreeing reads, or after 900 ms if it never settles; keeps the last translation 1.2 s after the source disappears.
- `LiveTranslationProvider`: 256-line cache, up to three preceding lines as DeepL context, and no cancellation of started requests. Context lines are unreviewed OCR text.
- `CaptionOverlay`: separate topmost window, no activation.
- Text without letters is read and shown in English but not sent for translation.

The older `tesseract` and `local` engines and the launcher defaults are unchanged; `local` is currently broken as described above.

## Evidence

| Check | Result |
| --- | --- |
| 24 saved crops, native pipeline, 48 requests | 48 succeeded, p50 45 ms, p95 105 ms |
| Same crops against 19 complete references | 19/19 exact |
| GTA replay (1080p30), real DeepL, frame to Turkish control | p50 310 ms, p95 384 ms, 8 writes (previously p50 2,343 ms on a different 45 s run) |
| RDR2 replay (4K source, software decoding) | p50 559 ms, p95 1,220 ms, 9 writes |
| Stand-in window through real capture and DeepL | 863 ms first write, then 279 and 309 ms |
| GTA replay twice with `--store`, 18 s | 7 of 7 lines stored; second run all from memory, p50 307 ms then 97 ms |
| Names in real DeepL requests | kept, with correct Turkish suffixes; protected text was not billed |
| Installer test | install, OCR, start, upgrade and uninstall passed; user data kept |
| English interface | home, names dialog, demo viewer with local OCR checked by screenshot |
| Full CTest | 115/115 Debug and Release |

Limits: references are assistant annotations; the 19 cases were seen during development. Timings are host frame to window control, not physical display. Caption placement, focus and clipping were checked in an isolated window, not visually over a captured game. Subtitle coverage was reviewed from screenshots, not counted. Small stylized world text remains unreliable.

## Next

1. Use the line history of a longer PS5 session to find misread, late and badly translated lines.
2. Count missed and late subtitles over an annotated clip.
3. Try the setup on a PC without developer tools.

Gemini stays disabled (`build/translation-context/gemini.disabled`). Private media, credentials and logs stay untracked. Earlier milestones and evidence: `git log -- docs/current-state.md`, [subtitle latency research](subtitle-latency-research.md), [roadmap](roadmap.md), [architecture](task-1-architecture.md), [ADRs](adr/).
