# Task 1 — Environment and Research Evidence

Inspection date: 2026-10-24 (Europe/Istanbul). Scope: analysis only. No application code, dependency installation, upstream modification, account changes, commits, or hardware experiments.

## Environment

| Item | Observed result |
| --- | --- |
| Repository | Only `.git` initially; unborn `main`; no tracked files or repository `AGENTS.md`. The guide from the previous conversation was absent. |
| Windows | x64. Exact host build is retained only in ignored local `.env`; no public machine fingerprint is required. |
| CPU | Observed locally; exact model retained only in ignored local `.env`. |
| RAM | Usable physical memory observed locally; exact value retained only in ignored local `.env`. |
| GPU | Integrated and discrete adapters observed; exact models retained only in ignored local `.env`. No capability test at this stage. |
| Shell | Windows PowerShell 5.1. |
| Git | `2.45.1.windows.1`. Repository ownership differs from sandbox identity; inspection used a command-local safe-directory override. No global Git settings changed. |
| Node / npm | `v24.19.0` / `11.17.0`. |
| Codex | Packaged binary reports `codex-cli 0.163.0`; not on PATH. Cache reporting a newer release is not an installed-version measurement. |
| C/C++ | Standalone GCC `16.1.0`, UCRT/POSIX/SEH, target `x86_64-w64-mingw32`. Version queries only; no compilation attempted. Local installation path is private. |
| CMake / Ninja | `4.4.1` / `1.13.2`. |
| Python | `3.14.7`; `py` launcher also present. |
| Package managers | Chocolatey `0.12.0` present; npm present. `winget`, Scoop, pacman, and vcpkg not on PATH. Nothing installed. |
| MSYS2 | Not found in standard installation locations; no pacman found. Standalone MinGW is not a complete MSYS2 environment. |
| MSVC / SDK | Visual Studio and Windows Kits directories exist, but no usable `cl.exe`, `clang-cl.exe`, developer environment, or complete Windows SDK was verified. Standard `vswhere.exe` path absent. Do not treat directory existence as installed prerequisites. |
| .NET | `dotnet` found; `--list-sdks` returned no SDKs. |
| chiaki-ng | Installed executable reports FileVersion/ProductVersion `1.9.9.0`. Qt6 and FFmpeg runtime DLLs present; this does not establish development SDK availability. Not launched. |

WMI/CIM hardware queries were denied by the sandbox; registry and narrowly scoped native queries supplied the observations above. PS5 firmware, game, network topology, codec, negotiated resolution/FPS, and actual Remote Play behavior remain unmeasured.

## Model Routing and Agent Configuration

The local model cache (fetched 2026-10-23, client `0.163.0`) lists `gpt-6.1-sol`, `gpt-6-astra`, `gpt-6-sol`, `gpt-6-luna`, `gpt-5.6-sol`, `gpt-5.6-terra`, `gpt-5.6-luna`, `gpt-reserve`, and `codex-auto-review`. A cache is not proof every model is allowed for delegation. This session's explicit delegation interface advertises Sol/Astra/Luna variants; `gpt-6-astra` was successfully selected for the architect agent, which confirmed its harness identity. Explorer ran with inherited settings.

The parent configuration selects `gpt-6.1-sol` with `medium` reasoning. This is configuration evidence, not independent attestation of the active parent model. No implementation was performed, and no model was silently substituted.

[Current official subagent documentation](https://learn.chatgpt.com/docs/agent-configuration/subagents) describes standalone `.codex/agents/*.toml` files requiring `name`, `description`, and `developer_instructions`, with optional `model` and `model_reasoning_effort`. Global `[agents]` settings include `enabled`, `max_concurrent_threads_per_session`, and default model/effort. Task 1 creates no configuration. Task 2 must validate candidate files against installed CLI behavior before claiming role routing works; do not copy historical configuration syntax without checking compatibility. If active Sol identity cannot be confirmed, use a separately and explicitly selected Sol implementation session before implementation.

## Pinned Upstream Research

Canonical repository: [chiaki-ng/chiaki-ng](https://github.com/chiaki-ng/chiaki-ng). The former `streetpea/chiaki-ng` redirects. Inspected main revision: **`c8bea2642d0e95402f373af55584a3b98cd89417`**, commit date 2026-10-09. Installed chiaki-ng `1.9.9.0` was not proven to correspond to that revision.

All source paths below resolve under [this pinned tree](https://github.com/chiaki-ng/chiaki-ng/tree/c8bea2642d0e95402f373af55584a3b98cd89417).

| Evidence | Finding |
| --- | --- |
| [.github/workflows/build-msys2.yml](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/.github/workflows/build-msys2.yml) | MinGW64 GCC, Qt6, CMake/Ninja, Python/protobuf, FFmpeg shared binaries, libplacebo and SDL2 compatibility build steps; target `chiaki`. |
| [.github/workflows/build-windows-x86.yml](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/.github/workflows/build-windows-x86.yml) | Clang 18 `clang-cl`, MSVC developer environment, Qt 6.9.*, Vulkan, Meson, Ninja, and vcpkg baseline `42bb0d9e8d4cf33485afb9ee2229150f79f61a1f`. A plain `cl.exe` build was not established. |
| [doc/platform-build.md](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/doc/platform-build.md) | Older AppVeyor/Qt5-era guidance; actual workflows take precedence. |
| [CMakeLists.txt](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/CMakeLists.txt), [gui/CMakeLists.txt](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/gui/CMakeLists.txt), [lib/CMakeLists.txt](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/lib/CMakeLists.txt) | Separate library/GUI/CLI/test/platform options. GUI needs Qt6, SDL2, libplacebo >=7.349.0; transport/library dependencies include threads, Opus, json-c, miniupnpc and crypto. vcpkg alone does not cover every GUI input. |
| [lib/src/videoreceiver.c](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/lib/src/videoreceiver.c) | `session->video_sample_cb` receives compressed samples, not decoded pixels. |
| [lib/include/chiaki/ffmpegdecoder.h](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/lib/include/chiaki/ffmpegdecoder.h), [lib/src/ffmpegdecoder.c](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/lib/src/ffmpegdecoder.c) | Availability notification plus `chiaki_ffmpeg_decoder_pull_frame`; result contains `AVFrame*`, PTS, duration and recovery flag. Pull drains to the latest frame under a mutex. Synthetic timing exists; PTS does not prove PS5 capture time. |
| [gui/src/streamsession.cpp](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/gui/src/streamsession.cpp), [gui/src/qmlbackend.cpp](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/gui/src/qmlbackend.cpp), [gui/src/qmlmainwindow.cpp](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/gui/src/qmlmainwindow.cpp) | Existing decoder consumer handles presentation and GPU transfer; frame free/clone paths establish lifetime responsibilities. A second pull consumer could steal presentation frames. No desktop decoded-frame PNG exporter or global receive-only mode was verified. Rendering snapshots and the console Share action do not establish desktop PNG export. |
| [test/CMakeLists.txt](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/test/CMakeLists.txt) | MUnit with CTest `unit`, including decoder timing tests. This does not dictate our independent core test framework. |
| [COPYING](https://github.com/chiaki-ng/chiaki-ng/blob/c8bea2642d0e95402f373af55584a3b98cd89417/COPYING) | AGPLv3 with OpenSSL permission; source SPDX uses `LicenseRef-AGPL-3.0-only-OpenSSL`. Preserve notices, attribution and applicable corresponding-source obligations when distributing changes. |

## Hardware Feasibility Matrix — Proposed, Not Executed

[Historical issue #449](https://github.com/chiaki-ng/chiaki-ng/issues/449) reports secondary-account streaming with a physical PS5 controller switched to the primary account, alongside intermittent disconnects on Linux/1.9.0. It neither validates Windows nor establishes a dependable workaround.

| Experiment | Required observation |
| --- | --- |
| Baseline without Remote Play | TV gameplay, active game/account and controller assignment work normally. Record conditions without account identifiers. |
| Primary-account stream | Observe physical-controller continuity, reassignment prompts, disconnects and TV output when starting/stopping the stream. |
| Secondary-account stream, only if needed and approved | Observe whether primary-account TV play remains possible and what account/controller restrictions occur. Do not assume success. |
| Controller lifecycle | Turn controller off/on, reconnect by its ordinary connection method, press PS and check reassignment/session effects. |
| Input isolation | Inspect available chiaki-ng options; test keyboard, mouse and attached PC controllers in a safe menu. Establish whether remote input is actually disabled or merely unused. Never use keepalive button injection to mask a failure. |
| Stability | Run the viable configuration continuously for 30 minutes while playing normally on TV. Record stream loss and controller/input disruption. |
| Window capture | Test SDR first; record window/content size, scaling, letterboxing, occlusion/minimization, resize and GPU selection. Export and reopen one PNG; confirm valid game content. |
| Recovery | Observe network interruption and restart without stale frames/results, repeated credentials in logs or unexpected controller reassignment. |

Normal TV gameplay failure blocks M0 regardless of frame delivery. Secondary-account behavior and remote-input isolation remain unresolved. Run no account-setting changes automatically. Previously observed official Remote Play connectivity problems have no supplied diagnostics; their cause and resolution remain unknown. [Sony's troubleshooting guide](https://www.playstation.com/en-us/support/games/ps4-remote-play-connection-troubleshooting/) documents connectivity prerequisites and restrictions, including video services and disc playback; do not attempt DRM bypass.

## Measurement Rules

Record CPU, GPU actually used, RAM, exact Windows build, PS5 firmware, game, chiaki-ng version, network topology/link type, codec, negotiated resolution/FPS, HDR/SDR, capture content dimensions and measurement method. No performance numbers were measured in Task 1.

Use monotonic timestamps for adapter receipt, crop start/end, and later OCR/cache/translation/display stages. Report sample counts, p50/p95, drops and observation interval. Time PNG encoding and disk I/O separately, outside the frame callback. Record process CPU and memory periodically, noting sampling method. WGC supplies rendered frames; capture FPS is not decoder FPS. Decode throughput needs trusted upstream counters or a later adapter. True PS5-to-display latency needs an external timing method; host-local elapsed time must be labelled accordingly.

[Microsoft capture documentation](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/screen-capture) establishes window capture surfaces, QPC-relative timestamps and pool lifetime constraints. Copy or retain through an explicit supported ownership mechanism before returning a frame; handle resize/device loss. Actual chiaki-ng capture compatibility remains experimental.
