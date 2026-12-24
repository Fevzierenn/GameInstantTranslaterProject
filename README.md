# Game Translation Companion

Live Turkish subtitles for English PS5 games, on Windows.

The app watches the [chiaki-ng](https://github.com/chiaki-ng/chiaki-ng) Remote Play window, reads the English text in an area you select, and shows the Turkish translation on top of the game. It never sends input to the game or changes your console settings.

![Home screen](docs/images/home.png)

## Features

- **One-click start:** a home screen for games, saved videos and settings
- **Local text recognition:** PP-OCRv5 runs on your CPU; images never leave your computer
- **Context-aware translation:** DeepL receives the current line and up to three previous lines
- **On-screen captions:** adjustable size, click-through, hidden when you switch windows
- **Remembers your setup:** reuses the last subtitle area you selected

## How It Works

```text
PS5 -> chiaki-ng window -> screen capture -> OCR (local) -> DeepL -> Turkish caption
```

In a 1080p gameplay video test, translations appeared about 0.3 seconds after the text was on screen (median). A 4K video took about 0.6 seconds.

## Status

Works with saved gameplay videos and a simulated game window. **It has not been verified in a real PS5 session yet.** Small or heavily stylized text can be misread.

There is no installer; the app runs from this folder.

## Requirements

- Windows 11 (tested)
- CMake 3.25+, Ninja and a C++20 compiler (tested with MinGW GCC 16)
- Python 3.14 (64-bit)
- A [DeepL API](https://www.deepl.com/en/developers) key
- chiaki-ng, connected to your PS5
- VLC, only for trying saved videos

The OCR runtime and models are not included in the repository. They must be in `build/ocr-candidates/ppocrv5`; see the [supply manifest](docs/text-detector-supply.json) and `tools/ocr_candidate_supply.py`. Setting them up on a new computer is not a single-step process yet.

## Build

```powershell
cmake --preset release -DCOMPANION_BUILD_WINDOWS_OCR=ON -DCOMPANION_BUILD_VIDEO_VALIDATION=ON
cmake --build --preset release
ctest --preset release
```

## Usage

1. Open chiaki-ng and connect to your PS5.
2. Run `Baslat.cmd`.
3. On first use, paste your DeepL key under **Ayarlar** (Settings) and click **Kaydet** (Save).
4. Click **Oyunu çevir** (Translate game) and draw a box around the subtitle area.

To try it without a console, choose **Video ile dene** (Try with a video).

## Privacy

Recognized text is sent to DeepL for translation. Your API key is stored as plain text in the `build/` folder, which Git ignores. Do not share that folder.

## Project Layout

| Path | Contents |
| --- | --- |
| `apps/` | Home screen, live viewer and diagnostic tools |
| `src/`, `include/` | C++ core and Windows adapters |
| `tools/` | OCR and translation workers, setup scripts |
| `tests/` | Automated tests |
| `docs/` | Design decisions and test results |

Start with the [current state](docs/current-state.md), [architecture](docs/task-1-architecture.md) and [roadmap](docs/roadmap.md). Third-party attributions are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
