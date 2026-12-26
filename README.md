# Game Translation Companion

Live Turkish subtitles for English PS5 games, on Windows.

The app watches the [chiaki-ng](https://github.com/chiaki-ng/chiaki-ng) Remote Play window, reads the English text in an area you select, and shows the Turkish translation on top of the game. It never sends input to the game or changes your console settings.

![Home screen](docs/images/home.png)

## Features

- **One-click start:** a home screen for games, saved videos and settings
- **Local text recognition:** PP-OCRv5 runs on your CPU; images never leave your computer
- **Context-aware translation:** DeepL receives the current line and up to three previous lines
- **On-screen captions:** adjustable size, click-through, hidden when you switch windows
- **Per-game settings:** each game keeps its own subtitle area and list of names to leave untranslated
- **Line history:** read back what was said, with search and timing
- **Saves DeepL quota:** repeated lines come from a local memory
- **English and Turkish interface:** switch with the button at the top right; captions are always Turkish
- **Shortcuts while playing:** `Ctrl+Alt+G` hides or shows captions, `Ctrl+Alt+Up/Down` changes their size, `Ctrl+Alt+Y` selects a new area

## How It Works

```text
PS5 -> chiaki-ng window -> screen capture -> OCR (local) -> DeepL -> Turkish caption
```

In a 1080p gameplay video test, translations appeared about 0.3 seconds after the text was on screen (median). A 4K video took about 0.6 seconds.

## Status

Tried by the owner on a real PS5 through chiaki-ng and found good enough to play with. Accuracy and delay have not been measured on a PS5; the timings above come from saved videos. Small or heavily stylized text can be misread.

## Requirements

- Windows 11 (tested)
- CMake 3.25+, Ninja and a C++20 compiler (tested with MinGW GCC 16)
- Python 3.14 (64-bit)
- A [DeepL API](https://www.deepl.com/en/developers) key
- chiaki-ng, connected to your PS5
- VLC, only for trying saved videos

The OCR runtime and models are not included in the repository. They must be in `build/ocr-candidates/ppocrv5`; see the [supply manifest](docs/text-detector-supply.json) and `tools/ocr_candidate_supply.py`. Setting them up on a new computer is not a single-step process yet.

## Installer

`packaging/build-installer.ps1` creates a Windows setup file that includes Python and the OCR models, so the target PC needs neither. See [packaging](packaging/README.md).

## Build

```powershell
cmake --preset release -DCOMPANION_BUILD_WINDOWS_OCR=ON -DCOMPANION_BUILD_VIDEO_VALIDATION=ON
cmake --build --preset release
ctest --preset release
```

## Usage

1. Open chiaki-ng and connect to your PS5.
2. Run `starter.cmd`. If you used the installer, open **Game Translation Companion** from the Start menu instead (**Oyun Çeviri Yardımcısı** if you installed in Turkish).
3. On first use, paste your DeepL key into **DeepL key** and click **Save**.
4. Choose your game or add it, and optionally list names under **Names**.
5. Click **Translate game** and draw a box around the subtitle area.

To try it without a console, choose **Try with a video**.

## Privacy

Recognized text is sent to DeepL for translation. Line history and remembered translations stay on your computer, in `config/local/profiles`; turn them off with **Save lines**. Your API key is stored as plain text in the `build/` folder, which Git ignores. Do not share that folder.

## Project Layout

| Path | Contents |
| --- | --- |
| `apps/` | Home screen, live viewer and diagnostic tools |
| `src/`, `include/` | C++ core and Windows adapters |
| `tools/` | OCR and translation workers, setup scripts |
| `packaging/` | Windows installer |
| `tests/` | Automated tests |
| `docs/` | Design decisions and test results |

Start with the [current state](docs/current-state.md), [architecture](docs/task-1-architecture.md) and [roadmap](docs/roadmap.md). Third-party attributions are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
