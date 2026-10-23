# M2 Verification — Windows FrameSource Spike

Date: 2026-10-24. Status: **PASS — scoped Windows FrameSource spike, including a short live chiaki-ng trial**.

## Scope and Decisions

Astra (`gpt-6-astra`) selected [ADR 0003](adr/0003-windows-capture-c-abi-bridge.md): a private C17 WinRT/D3D bridge behind the C++20 `WindowCaptureSource`, using existing MinGW headers/libraries. Sol was explicitly routed as `gpt-6.1-sol` and confirmed its harness identity. Explorer verified the available C ABI; one independent Sol reviewer inspected the completed native implementation. No separate tester agent was needed.

No dependencies were installed, system headers/services changed, accounts/input modified, chiaki source patched, or commits/pushes created. After the user explicitly confirmed game content and authorized a short trial, the coordinator ran the Release capture CLI against the single visible window of the verified chiaki process. No input was sent.

## Implemented

- Optional `companion_windows` target and explicit-PID `capture_cli`; core/mock remain independently buildable.
- Two-buffer WGC pool, bounded owner-thread polling, staging texture readback and immutable BGRA8 SDR CPU frames.
- Shared process-wide session IDs and allocation-free portable error category/native code/stage diagnostics. Mock retains its string error helper too.
- Dimension/stride/byte guards; defaults 4096x2304, 40 MiB per CPU frame, three retained allocations tracked across restart. Pool/staging/PNG storage is additional.
- Explicit window/PID checks, minimized-window empty polling, size-transition discard/recreation and typed closure/device errors. No automatic target replacement or reconnect.
- Bounded timing samples and optional WIC PNG encoding into memory followed by a separate disk write. Output stays directly inside local `captures/` and cannot overwrite an existing file.

The caller initializes WinRT on its owner thread and keeps the apartment alive through source destruction. The CLI manages that lifetime. No application workers/frame callbacks are created; Windows has internal capture workers. Core headers contain no Windows/Qt/FFmpeg types.

## Verification Results

Toolchain: existing Windows x64 MinGW GCC 16.1.0 (UCRT/POSIX/SEH), CMake 4.4.1 and Ninja 1.13.2. No compiler warnings reported under configured warning flags.

| Check | Result |
| --- | --- |
| Debug configure/build + CTest | PASS, 10/10 |
| Release configure/build + CTest | PASS, 10/10 |
| `COMPANION_BUILD_WINDOWS_CAPTURE=OFF` configure/build | PASS; C++ core/mock only |
| Capture-OFF CTest | PASS, 2/2 |
| Debug opt-in synthetic capture | PASS on the interactive user desktop |
| Release opt-in synthetic capture | PASS on the interactive user desktop |
| Actual chiaki window capture | PASS: 245 delivered frames in 5.01182 seconds, zero reported capture errors |
| Actual chiaki PNG | PASS: decoded/viewed and PNG chunk integrity checked; 1920x1080 game-menu content |

Ordinary CTest covers existing ownership/layout/regions/lifecycle tests, invalid native target handling, help and six CLI rejection cases. Rejection cases assert expected stderr as well as a nonzero exit, so an unrelated process-lookup failure cannot masquerade as argument validation. Ordinary CTest does not create/capture a desktop window.

The explicitly invoked synthetic integration executable creates only its own colored window. It verified center pixels, capacity exhaustion/recovery, resize, WIC PNG roundtrip dimensions and pixels, cancel/restart, window closure and retained storage after source destruction. This proves native readback for that generated target, not chiaki-ng rendering or PS5 performance.

Inside the Codex sandbox, `CreateForWindow` failed at native stage 11 with `0x80070424`. The identical binaries passed using narrowly approved execution in the interactive user context. No service was installed/enabled/reconfigured. User desktop context is therefore a runtime prerequisite; successful WinRT activation alone was insufficient.

## Independent Review

Read-only review covered COM/IClosable/unmap cleanup, resize, overflow/RowPitch, retained capacity across restart, session IDs, noexcept error conversion, bounded polling/samples, WIC encoding, CLI selection/path/overwrite behavior and the build boundary. No verified actionable correctness bug was reported. The review's optional CLI-test diagnostic check was implemented and both suites rerun successfully. Native capture was not repeated after this test-only change.

## Usage

From the repository root, after confirming chiaki-ng displays the intended game:

```powershell
Get-Process -Name chiaki | Select-Object Id, ProcessName
.\build\debug\capture_cli.exe --pid 12345 --seconds 5 --png captures/m2-frame-01.png
```

Replace `12345` with the intended process ID. If more than one visible window belongs to it, supply its explicit decimal `--hwnd`; no arbitrary window is selected. Only an executable named `chiaki.exe` is accepted. A PID/HWND are local selection identifiers, not PSN identifiers. Do not dump window titles or account settings.

The opt-in generated-window test is separate:

```powershell
.\build\debug\synthetic_capture_test.exe --run
```

It needs an interactive desktop and is not registered in CTest. See [README](../README.md) for builds and capture-OFF configuration.

## Live Trial Conditions and Measurements

The live trial used Release code on Windows x64 with the existing MinGW toolchain. The inspected output shows a game pause/settings/menu view, not a sustained action-gameplay benchmark. A wireless PS5 controller handled primary-account gameplay while chiaki-ng used a secondary account. Exact game, host hardware/build and network topology are retained only in ignored local `.env`. Actual decode/readback GPU and CPU/memory utilization were not sampled during this run. chiaki-ng executable version was last observed as 1.9.9.0. Codec, negotiated stream resolution/FPS, PS5 firmware and HDR/display state remain unrecorded. Capture output uses the BGRA8 SDR path; this is not HDR tone-map validation.

| Observed metric | Result |
| --- | --- |
| Requested / observed capture interval | 5 seconds / 5.01182 seconds |
| Observed / delivered WGC frames | 245 / 245 |
| Observed WGC delivery rate | 48.8845 FPS |
| Replacements / capacity drops / resize drops | 0 / 0 / 0 |
| Empty polls / reported capture errors | 80 / 0 |
| Last CPU frame | 1920x1080, stride 7680 bytes |
| PNG | `captures/m2-live-01.png`, 1,458,926 bytes; local and ignored |
| PNG SHA-256 | Retained only in ignored local `.env`; original image is private |
| PNG encoding / write+close | 129.003 ms / 1.2033 ms, after capture loop |

All 245 delivered frames contributed timing samples:

| Host-local stage | p50 | p95 |
| --- | --- | --- |
| Whole poll, including GPU work | 1.8121 ms | 2.6685 ms |
| Acquisition before GPU copy/map | 0.0215 ms | 0.0419 ms |
| GPU copy/map | 1.7888 ms | 2.6270 ms |
| Immutable CPU copy | 1.6493 ms | 2.2951 ms |

Whole-poll timing overlaps the GPU/acquisition rows; do not sum them as independent stages or sum percentiles into an end-to-end percentile. Zero reported drops describes adapter accounting, not proof of zero decoder/transport/internal-pool losses. The 1920x1080 dimensions describe captured window pixels, not negotiated stream resolution. The PNG includes application chrome and a Remote Play notification; a video-content rectangle still needs calibration.

## Measurement Semantics and Remaining Limits

CLI output records numeric target selection, elapsed time, frames observed/delivered/replaced/dropped, empty polls/errors and observed WGC FPS. It reports p50/p95 of at most the first 4096 delivered samples for whole poll (including GPU work), pre-readback acquisition, GPU copy/map and immutable copying. Host acquisition time samples poll entry; WGC source time uses 100 ns units and is not PS5 time. Statistics count frames actually observed by polling, not all internally produced frames.

PNG encoding time is separate from write/close time; write/close does not prove physical disk flush. No CPU/GPU utilization benchmark has run. A CLI duration limits admission to the polling loop, but a synchronous D3D map/close can delay return; there is no hard cancellation deadline.

SDR is the supported experiment. HDR tone mapping, true game-content rectangle, minimization recovery on chiaki-ng, protected content, long-run native memory behavior, other toolchains/platforms and sustained gameplay performance remain unverified. Chrome and temporary app overlays remain in window capture. OCR, image cropping, translation, mobile and production UI are outside this milestone.

M2's scoped live-source gate is closed. Recommended next task: M3 video-content calibration, up to three user-defined regions, cropping and change detection, with separate architecture/provider decisions before OCR. Do not infer decoded FPS, translation latency or mobile readiness from this trial.
