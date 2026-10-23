# ADR 0003 — Windows Capture Through a Narrow C ABI Bridge

Status: implemented and validated for the scoped M2 spike; see [synthetic and live results](../m2-verification.md).
Architecture owner: Astra (`gpt-6-astra`). Implementation: explicit Sol (`gpt-6.1-sol`). Date: 2026-10-24.

## Context / Problem

M0 established normal TV/controller gameplay with external chiaki-ng and a valid rendered-window PNG for the tested setup. The next step is continuous image delivery behind the portable `IFrameSource` contract, without changing chiaki-ng or installing dependencies.

Installed MinGW GCC 16.1 has WinRT capture headers under its target-specific include directory. Explorer verified C17 compilation/linking and runtime WGC activation/WIC factory creation. Direct C++ inclusion fails due to duplicate generated `IReference<BYTE>`/`IReference<boolean>` definitions; `CINTERFACE` under C++ also fails generated aliases. The Direct3D WinRT interop header is absent. Activation does not prove capture/readback.

## Decision

Keep core and the public adapter C++20. Put WinRT/D3D calls in a private C17 translation unit using shipped generated C interfaces. Use an opaque handle and plain C bridge structs; native headers remain outside core. Enable C only for the optional Windows capture target. Link existing `runtimeobject`, `d3d11`, `dxgi`, `windowscodecs`, `ole32` and `uuid` libraries.

Add only the missing Direct3D11 device-bridge function and `IDirect3DDxgiInterfaceAccess` declarations in a conditional adapter-local compatibility header. Preserve the exact GUID, calling convention, signatures and source attribution. Prefer the real header when available. Do not change system headers or duplicate broader interfaces. Official reference: [pinned Microsoft header](https://github.com/microsoft/win32metadata/blob/2f767671802301cf043c717d66bf004ed7863487/generation/WinSDK/RecompiledIdlHeaders/um/windows.graphics.directx.direct3d11.interop.h), file blob `69bb820f9cb50721e5ac3adfe7216661e3dec086`.

## Lifecycle and Ownership

Initialize WinRT on the owning CLI thread. Use a two-buffer free-threaded capture pool with owner-thread polling, no frame callback and no application worker. Poll at most two frames per call and process the latest observed frame; concurrent production prevents a promise of the globally newest frame. Empty/minimized periods yield no frame and diagnostics. Target identity/window closure and device loss must be handled explicitly; no automatic target replacement or reconnect.

Copy GPU pixels through a staging texture into immutable owned `Frame` storage. Respect row pitch and overflow checks. Hold native frame/surface access until readback finishes; unmap/close on every path. Query `IClosable` explicitly for capture objects. On resize, discard the transition frame, release its references, then recreate the pool/staging resources.

Default bounds: 4096x2304 content, 40 MiB per CPU frame, three outstanding immutable frame allocations tracked across stop/restart. Pool exhaustion discards work before readback. These CPU bounds are not a total-process RAM limit; pool/staging storage is additional. Stop/cancel releases source resources while preserving retained frames. GPU mapping may block; cancellation has no hard latency guarantee.

Extract process-wide session allocation shared by mock/native sources. Add allocation-free portable error categories with optional numeric native codes. Catch failures inside `take_latest() noexcept`; never log account data/window titles. Sequence IDs count delivered frames. Host acquisition sampling and optional WGC source timestamp units must be documented; neither is PS5 capture time.

M2 is SDR-only. Window chrome/overlays remain captured; do not infer the video-content rectangle or implement OCR-region cropping here.

## Alternatives Considered

- Install MSVC/Windows SDK/C++/WinRT: conventional projection with new prerequisites; unnecessary before testing available C ABI.
- Patch installed generated headers: fragile machine-local maintenance; rejected.
- Add C#/Python runtime or fork chiaki-ng: expands stack/ownership before evidence requires it.
- Desktop duplication/GDI capture: different surface/window/occlusion semantics; do not silently replace the selected API.

## Pros and Cons

The C bridge uses available tools and keeps platform types isolated, at the cost of more explicit COM cleanup and a small compatibility shim. Synchronous readback is simple to validate but may dominate latency. Polling avoids callback races while requiring the caller to service delivery regularly.

## Consequences and Risks

The experiment selects one explicit chiaki process/window, rejects ambiguity and never captures an arbitrary desktop. It sends no game input or account/configuration changes. Live capture requires confirmation that the target displays game content. Output PNGs stay in ignored local storage. Preserve the working M0 account/controller arrangement and recheck interference during integration.

HDR/color behavior, unavailable/locked desktop access, hybrid-GPU readback, protected content, resize/closure cleanup and slow-consumer limits need validation. Do not equate capture FPS with decoded FPS or local timing with end-to-end translation latency.

## Validation

Run Debug/Release builds and hardware-independent CTest. Add an opt-in synthetic-window integration test for pixels, resize, closure, retained lifetime, bounded capacity and cancel/restart. Ordinary CTest must not capture the user's desktop. Then run bounded capture of the confirmed chiaki window, inspect exported pixels and report observed results or the exact blocker.

Record acquisition, GPU copy/map and immutable-copy time separately with bounded samples. Encode PNG to memory before disk writing to separate encoding and I/O. No OCR, translation, mobile implementation, dependency installation, commit or push belongs to this spike.

References: [Microsoft capture lifecycle](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/screen-capture), [HWND interop](https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.capture.interop/nf-windows-graphics-capture-interop-igraphicscaptureiteminterop-createforwindow), [D3D11 device bridge](https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.directx.direct3d11.interop/nf-windows-graphics-directx-direct3d11-interop-createdirect3d11devicefromdxgidevice), [DXGI interface access](https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.directx.direct3d11.interop/ns-windows-graphics-directx-direct3d11-interop-idirect3ddxgiinterfaceaccess).
