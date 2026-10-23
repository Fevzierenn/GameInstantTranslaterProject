# Task 2 Verification — Repository Bootstrap

Date: 2026-10-24 (Europe/Istanbul). Scope approved by the user after Task 1. No real capture, OCR, translation, mobile implementation, dependency installation, PS5 experiment, upstream modification, commit or push occurred.

Historical Task 2 snapshot: the M0/M2 work happened later. For latest state and test counts, read [the session handoff](current-state.md) and [M2 verification](m2-verification.md), not this report's original remaining-work section.

## Implemented

- CMake/Ninja Debug and Release presets; C++20 portable library and deterministic CLI.
- Immutable copied BGRA8 SDR frames with overflow/layout/time-base validation and explicit ownership.
- One-slot latest-frame delivery; mock limited to three outstanding frame allocations.
- Single-owner-thread source lifecycle with explicit stop/cancel/error/restart and distinct session IDs. Sources are noncopyable/nonmovable.
- Configuration and pixel-bound mapping for at most three normalized regions; no image cropping or OCR processing.
- Dependency-free behavioral tests and compile-time source-identity checks.
- Contributor guide, README, ignore rules, ADRs, learning notes, hardware feasibility plan, four agent roles and public-message terminal watcher.

## Model and Agent Evidence

Task 1 architecture was authored by explicitly selected `gpt-6-astra` and accepted by the user. Task 2 reused those decisions without another architecture round. The implementation worker was explicitly selected as `gpt-6.1-sol` and confirmed its harness identity. An independent reviewer was explicitly requested with `gpt-6.1-sol` / high reasoning; its own tool context did not independently expose runtime identity. No separate tester or explorer was used in Task 2.

The coordinator's configured model is `gpt-6.1-sol`; configuration alone does not independently attest the active parent runtime. See [agent workflow](agent-workflow.md) for terminal `/status`, startup commands and evidence boundaries.

## Build and Test Results

Environment: Windows x64 (exact host build retained privately), standalone MinGW GCC 16.1.0 UCRT/POSIX/SEH, CMake 4.4.1, Ninja 1.13.2. Dependencies were already installed. No download is required by CMake.

| Validation | Result |
| --- | --- |
| `cmake --preset debug` | PASS |
| `cmake --build --preset debug` | PASS |
| `ctest --preset debug` after review fix | PASS: 2/2 (`core_tests`, `debug_cli_smoke`) |
| `cmake --preset release` | PASS |
| `cmake --build --preset release` | PASS |
| `ctest --preset release` after review fix | PASS: 2/2 |
| Direct `build/debug/debug_cli.exe` | PASS: exit 0, expected three output lines |
| GCC warnings | None reported with configured `-Wall -Wextra -Wpedantic` on the library |
| Agent TOML syntax and required fields | PASS: four definitions |
| Installed Codex 0.163.0 strict config/read and ephemeral initialization | PASS with process-local project trust; no model turn submitted |
| Terminal watcher `-Once` | PASS: selected public records displayed |

`core_tests` covers copied pixels, padded stride, layout overflow/invalid size, timestamp validation, normalized bounds/NaN/infinity/count, region generation and resizing, pending replacement, capacity exhaustion/recovery, stop/cancel/error/restart, distinct source sessions and retained lifetime after source destruction. Tests use explicit throwing checks that remain active in Release; this is not a claim of measured code coverage.

The implementation worker built both configurations and reran them after its fix. The coordinator subsequently confirmed both CTest suites and CLI output. Test duration is incidental and is not a pipeline performance benchmark.

## Independent Review

One verified P2 finding: implicit source copy/move operations could duplicate session/sequence identity and replace outstanding-frame tracking. Sol deleted those operations on `IFrameSource` and `MockFrameSource` and added four type-trait assertions. The reviewer inspected the fix and closed the finding. No other actionable C++/CMake correctness findings were reported within the single-thread contract.

## Configuration Validation Limits

The initial sandbox could not provide Codex's home directory. A narrowly approved external-to-sandbox CLI invocation performed configuration-only checks without printing raw prompts, credentials or account data. The checkout was initially untrusted; a child-process trust override loaded its project layer. No global trust setting was changed.

The installed CLI accepted strict project configuration and an initial ephemeral thread initialization. A later initialization probe timed out and exposed a pipe-reader cleanup hang; the validator was corrected to avoid closing a reader still held by its daemon thread, and the final check uses configuration reading only. No model turn was submitted. Standalone role support was verified against its version-pinned upstream parser/loader. `debug prompt-input` omits resolved tool-role definitions and was not used as discovery proof. The check does not expose the resolved role registry or prove a native CLI custom-role spawn. Live explicit Sol/Astra delegation and native role-file activation are distinct facts; use a trusted interactive session for the latter.

## Remaining Risks and Next Step

M0 is **NOT RUN**. TV/controller continuity, primary/secondary account behavior, remote-input isolation, real-stream quality, 30-minute stability, PNG export and performance remain unverified. The mock has no background workers, production buffer pool, automatic network retry or latency instrumentation. MSVC/SDK, WGC, other platforms and native sanitizers were not tested.

Recommended next authorized task: conduct the user-assisted M0 feasibility session with installed unmodified chiaki-ng using [the test plan](chiaki-feasibility-test-plan.md), then evaluate the minimum capture-toolchain prerequisites. A successful mock build does not satisfy M0 or authorize M2 integration.
