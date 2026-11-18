# Repository Guidelines

## Scope and Architecture

Start each new session with `docs/current-state.md`; open deeper references only as needed. Update that short handoff after milestones or new hardware evidence, replacing stale state instead of appending transcripts. Preserve evidence labels; never record secrets.

Game Translation Companion validates a PS5-to-Turkish pipeline on Windows. OCR must preserve every visible text item inside the user-selected region, including HUD, names and punctuation; do not silently filter by semantic category or confidence, guess clipped text, or equate subtitle-only recall with full-region completeness. Read `docs/current-state.md` for current milestone status and consult relevant ADRs. Reuse verified research unless new evidence requires revisiting it. Core is C++20; private Windows bridge is C17. Preserve working TV/controller gameplay. New milestones and installs require authorized scope.

## Project Structure

`include/companion/` contains portable contracts; its `windows/` subtree is platform-specific. `src/core/` implements frames/regions; `src/adapters/{mock,windows}/` contains sources. `apps/{debug_cli,capture_cli,regions_debug}/` demonstrates delivery and region processing. `tests/` contains CTest and opt-in synthetic coverage. `docs/` holds decisions and evidence. `tools/` provides agent observability/configuration checks; `.codex/agents/` defines roles.

## Build and Test Commands

Use CMake 3.25+, Ninja and a C++20 compiler on PATH:

```powershell
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
.\build\debug\debug_cli.exe
```

Repeat with `release` for native changes. Capture-OFF builds use `-DCOMPANION_BUILD_WINDOWS_CAPTURE=OFF`. Ordinary CTest never captures the desktop; `synthetic_capture_test --run` is explicit and targets its own window. Live capture needs a confirmed game target. Keep checks active in Release; never report mock/synthetic results as PS5 evidence.

## Coding Conventions

Use four spaces, `snake_case` functions/variables/files and `PascalCase` types. Keep core code free of Windows, Qt and FFmpeg types. No formatter or linter is configured; compiler warnings include `-Wall -Wextra -Wpedantic` or `/W4`. Document ownership and thread affinity. A retained frame must survive source shutdown. Source identity must not be copied or moved.

## Agent Workflow and Communication

Communicate with the user in Turkish; write code, comments and engineering documents in English. At task start, announce requested/configured models and distinguish runtime evidence. Use `opencode-go/glm-5.3` for coordination, architecture, implementation and review. The earlier `gpt-6.1-sol`/medium preference was removed by explicit user directive on 2026-11-18; all project work runs on the user's configured OpenCode Go subscription, and subagent dispatch to other providers requires working credits. Astra is not a mandatory decision manager; do not escalate to it without a new user request. Prefer one agent to conserve tokens; use focused specialists only when useful, at most three concurrently, with separate file ownership. Verify routing; never substitute silently. Record selected public handoffs/results with `tools/write-agent-event.ps1`; summaries must be labelled. Never log private reasoning or secrets.

## Contributions and Security

Use focused imperative English commit subjects, following existing history. PRs should state behavior, validation, limitations and linked issues; add sanitized synthetic screenshots for UI changes when helpful. Do not commit, push or publish without authorization. Never store PSN identifiers, tokens, registration keys, API secrets or local Chiaki settings in tracked files or logs.

