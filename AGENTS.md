# Game Translation Companion

Live Turkish captions for English PS5 games on Windows: chiaki-ng window -> capture -> local OCR -> DeepL -> caption over the game. The product is the home screen (`starter.cmd`), which starts the live viewer.

Read `docs/current-state.md` before changing code: it holds the current status, measurements and open work. Most other files in `docs/` record past experiments; check them against the code before relying on them.

## Commands

```powershell
cmake --preset debug -DCOMPANION_BUILD_WINDOWS_OCR=ON -DCOMPANION_BUILD_VIDEO_VALIDATION=ON
cmake --build --preset debug
ctest --preset debug                        # all tests
ctest --preset debug -R live_text_tests     # one test
```

- Pass both options when configuring a new build folder. They are off by default, and without them the OCR adapter, video replay and many tests are left out.
- Run the full tests in `debug` and `release` before reporting native or worker changes as done. `starter.cmd` starts the `release` build.
- Try the live pipeline without a PS5: `powershell -NoProfile -File tools/start-live-ocr.ps1 -Live -ReplayVideo <video>`. This uses DeepL quota.
- Build the installer: see `packaging/README.md`.

## Conventions

- Talk to the user in Turkish. Write code, comments, documents and commit messages in English. Captions are always Turkish.
- The interface has two languages. Write each visible text as `tr(L"Turkish", L"English")` (`apps/ui_language.hpp`); the history page keeps its texts in `TEXTS` in `tools/line_records.py`.
- C++20 for the core and apps, C17 for the Windows bridge. Four spaces, `snake_case` functions, variables and files, `PascalCase` types. No formatter is configured.
- Keep Windows, Qt and FFmpeg types out of `include/companion/*.hpp` and `src/core/`. Platform code goes in `src/adapters/windows/` and `include/companion/windows/`.
- A retained frame must stay valid after its source shuts down.
- New Python workers and scripts go in `tools/`, with tests registered in `CMakeLists.txt`.

## Product rules

- OCR keeps every readable text item in the selected area, including HUD, names and punctuation. Do not filter by category or confidence, and do not guess clipped text.
- Never send input to the game or change console settings. Playing on the TV with the controller must keep working.
- Captions must not take focus or block clicks.
- Send only recognized text to DeepL, never images.
- Do not call Gemini or remove `build/translation-context/gemini.disabled` unless the user asks for it.

## Gotchas

- Run `ctest` and the built programs from PowerShell. In Git Bash they load the wrong runtime DLLs and fail with `0xc0000139`.
- Live mode uses `tools/ocr_fast_worker.py` (engine `fast`). The older `local` engine is broken; do not build on it.
- `tools/ocr_*_candidate_*.py` are past experiments, not patterns to copy.
- `build/` is not disposable: it also holds the DeepL key, the OCR runtime and the models, none of which are in Git. Clean only `build/debug` or `build/release`.
- `config/local/` holds the user's games, name lists and line history. Tests must use temporary folders instead.

## Evidence

- State what a result was measured on: mock, synthetic window, saved video or real PS5. Only a real session counts as PS5 evidence.
- Ordinary `ctest` never captures the desktop. `synthetic_capture_test --run` captures only its own window. Capture a live game only when the user has confirmed the target window.
- After a milestone or a new measurement, update `docs/current-state.md` by replacing outdated text, not by appending a log.

## Git and security

- Commit and push only when the user asks. Use short imperative English subjects and no co-author or AI attribution lines.
- Never put API keys, tokens, PSN identifiers, registration keys, Chiaki settings, personal email addresses or game captures in tracked files or logs. Do not print the contents of credential files.
- Review the staged diff before each commit; `.gitignore` does not protect files that are already tracked.
