# Game Translation Companion — Task 1 Architecture

Status: accepted by user approval to proceed with Task 2, 2026-10-24. Architecture agent: `gpt-6-astra`. This records the Task 1 analysis; subsequent mock build/test results are in [Task 2 verification](task-2-verification.md). Verified sources, environment limitations and the proposed hardware matrix are in [the evidence appendix](task-1-evidence.md). Hardware feasibility remains untested.

Historical analysis: hardware feasibility and Windows capture were subsequently validated. Read [current state](current-state.md) and [M2 results](m2-verification.md) for progress after this initial specification; retain the original analysis below as decision context.

## 1. Integration Strategy

Start M0 with installed, unmodified chiaki-ng and a Window Capture experiment. Windows Graphics Capture (WGC) is the proposed capture API; actual compatibility remains untested. A screenshot validates a rendered-image proxy, not decoded-frame timing. If measurements establish inadequate quality or latency, reconsider a minimal decoded-frame adapter in a public fork.

| Option | Complexity and debugging | Expected performance, not measured | Maintenance, coupling and portability |
| --- | --- | --- | --- |
| A: Window Capture | Lowest session-integration effort; diagnose capture/window issues separately. | Adds rendering/composition/readback; sensitive to scaling and window state. | No source patches; Windows adapter; portable core retained, mobile needs another source. |
| B: Fork adapter | Moderate native ownership/concurrency work; build and renderer debugging. | Avoids composition; GPU readback/conversion may still dominate. | Small upstream patch surface if isolated; reusable native boundary, platform builds still required. |
| C: Own libchiaki client | Highest: registration, transport, decoding, input and reconnect orchestration. | Maximum control, no automatic performance guarantee. | Highest protocol/dependency ownership; potential native mobile reuse with substantial integration cost. |

Do not modify upstream for the first experiment. `video_sample_cb` supplies encoded samples. A future B adapter must tap the existing decoded-frame consumer, retain/copy safely, and avoid a second `pull_frame` consumer that could steal rendering frames. Native decoder PTS is not a verified PS5 capture timestamp.

## 2. Boundaries and Language Allocation

Intended flow: `FrameSource -> regions -> change detection -> OCR -> cache/context -> translation -> debug display`.

Use a framework-free C++20 core for frame/source contracts, bounded scheduling primitives and region configuration. Keep Win32/WinRT, Qt, FFmpeg and PSN types inside adapters. Native C/C++ is appropriate for libchiaki/FFmpeg and capture interop; it is not required for every product component.

C# remains suitable for async orchestration, caching, context and Windows UI, but adds an absent .NET SDK and native interop. Python is useful for offline experiments and benchmark analysis; runtime packaging and mobile reuse are weaker. Defer the debug UI framework until the capture toolchain is validated. Separate OCR and translation provider contracts permit later replacement. Future Android/iOS clients reuse portable logic where practical and supply native frame/UI adapters.

## 3. Minimal FrameSource Contract

Deliver immutable owned frames: session ID, increasing sequence ID within a session, monotonic host acquisition timestamp, optional source PTS/time base, dimensions, row stride, pixel format and color metadata. Initially normalize to top-left CPU BGRA8 SDR; validate dimensions, buffer length and overflow, with `stride >= width * 4`. Do not assume packed rows. GPU readback, conversion and HDR handling belong to adapters.

Retained frames remain valid independently of later callbacks. Use bounded storage and one pending frame; replace stale pending work, count drops and never block the decoder/render thread. Pool exhaustion drops incoming work. No borrowed decoder pointer or returned capture surface may escape.

Start/stop/cancel have explicit states and repeat-call behavior; repeated start must not create duplicate producers. Stop prevents further callbacks, joins workers and releases source-owned work. Client-held frame storage must remain valid independently of source lifetime. Reconnection starts a new session; old work/results cannot update it. Use cancellable bounded-backoff retries for transient disconnections; access denial, unsupported formats and fatal errors require explicit handling. Never retry authentication indefinitely.

Regions use normalized `(x, y, width, height)` inside the video-content rectangle, excluding window borders/letterboxing. Validate finite values, positive extents and at most three regions. Pixel conversion floors starts, ceils ends and clamps to current dimensions. Region edits advance a generation and invalidate prior detection/results; resizing remaps coordinates.

Later stages run stabilization/change detection before OCR, deduplicate text, and keep only latest pending regional work. Translation cache identity includes game, languages, text and provider/model/glossary/prompt/context versions. Bound recent dialogue and game-specific terminology memory. Display Turkish output using normalized positions. These stages are design boundaries, not Task 2 implementations.

## 4. Windows Build and Dependency Strategy

Use existing GCC 16.1, CMake 4.4.1 and Ninja 1.13.2 for the mock/core bootstrap. Compilation remains to be verified. Use CTest with a small dependency-free test executable initially; a larger framework can be justified later. Upstream uses MUnit, but our standalone core need not inherit it.

The standalone UCRT MinGW installation does not establish WGC or upstream build compatibility. Upstream CI supports a substantial MSYS2/MinGW64 route and a clang-cl/MSVC-environment route with Qt6, vcpkg and other dependencies. No usable MSVC/Windows SDK or .NET SDK was verified locally. Select and approve any missing capture prerequisites separately; avoid mixing incompatible C++ ABIs or UCRT/MSVCRT dependencies.

For A, keep chiaki-ng external. For B, prefer a pinned external fork checkout/build with minimal patches and upstream synchronization; pin recursive submodules and downloaded inputs too. A submodule adds explicit checkout coupling; vendoring creates unnecessary update/notice overhead. Direct libchiaki consumption entails option C's responsibilities. Preserve upstream notices and applicable source obligations; see the short compliance note in the appendix.

## 5. Validation and Blocking Risks

**Mandatory functional gates:** an uninterrupted 30-minute Remote Play session while normal TV/controller gameplay continues; usable game images; one valid exported/reopened PNG; no leaked credentials or registration data. Account/controller tests must cover primary and secondary accounts, reassignment, reconnects, remote input interference and actual input-disable/isolation behavior. Secondary-account success and a global receive-only mode are unverified. Failure of ordinary TV gameplay blocks M0.

**Performance targets:** sustained decoded delivery >=30 FPS where supported; prefer a 1080p trial. Window Capture FPS is reported separately and cannot prove decoder throughput. No numeric latency budget is established yet.

**Experiments:** measure frame delivery, readback/conversion and crop latency independently; later measure OCR/cache/translation/display. Separate PNG encoding from disk I/O. Record latency distributions, drops, CPU/RAM and benchmark conditions listed in the appendix. Host-local latency is not PS5-to-display latency.

Without PS5: deterministic mock frames test lifetime, padded stride, dimensions, normalized regions, latest-frame replacement, stop/cancel, reconnect generations and errors. Build smoke tests configure/build/run CLI/CTest. Later provider fixtures cover dedup/cache behavior; hardware tests own authentication, video quality, controller behavior and network recovery. Native lifetime bugs, HDR conversion, unstable networks, DRM-restricted apps and future platform integration remain risks. The prior official Remote Play connectivity problem has no diagnostic evidence and remains unresolved.

## 6. Exact Next Task — Bootstrap Only, After Approval

Proposed structure: `include/companion/`, `src/core/`, `src/adapters/mock/`, `apps/debug_cli/`, `tests/`, `config/`, `docs/`, and `.codex/agents/`.

1. Add CMake project/presets, minimal core and deterministic mock CLI using the existing toolchain.
2. Implement source/frame ownership and lifecycle contracts plus focused tests; no image cropping pipeline, OCR, translation or complete capture adapter.
3. Add README, `.gitignore`, contributor instructions, significant ADRs, learning notes and `docs/chiaki-feasibility-test-plan.md`; exclude all secrets/local settings/build output.
4. Validate architect/explorer/tester/reviewer TOML roles against installed Codex and confirm explicit Sol implementation routing. Configuration alone is not runtime proof.
5. Configure/build/test, obtain one focused independent review if useful, fix verified findings and report limitations.

Task 2 and M0 hardware execution require explicit user approval. A mock bootstrap can proceed while M0 is open; real integration must respect the TV/controller feasibility gate. No mobile work, dependency installation, fork publication, commits or pushes are authorized here.
