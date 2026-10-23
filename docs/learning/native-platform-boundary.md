# Keeping a Native Platform Boundary Small

## Why the Boundary Exists

Windows Graphics Capture uses WinRT objects, D3D11 textures and explicit native lifetimes. The translation pipeline should not inherit those types: future Android and iOS sources use different APIs, while frame ownership, region configuration and scheduling remain useful.

The existing MinGW toolchain exposes the capture API as generated C declarations. Its C++ projection has conflicting generated types. A private C17 bridge lets the project use available headers without changing them or introducing another application framework. This is a local toolchain adaptation, not a requirement to write the product in C.

## How It Works

The C bridge owns native objects behind an opaque handle. Its private API returns plain sizes, status values and a temporary mapped pixel view. The C++ adapter copies that view into a portable immutable frame, then releases native access. Public core types contain no WinRT or D3D pointers.

Calling convention and pointer ownership matter at this boundary. A successful COM query returns a reference that must be released. A capture object may implement `IClosable` through a separate interface; `Release` and `Close` have different responsibilities. A mapped texture must be unmapped before its storage is released. Every early return must preserve those rules.

The missing Direct3D interop declarations are an exceptional small shim tied to an official source revision. Reproducing entire SDK interfaces by hand would create unnecessary ABI and maintenance risk.

## Alternatives and Trade-offs

C++/WinRT offers more convenient wrappers when its toolchain is available. Installing that stack may eventually be worthwhile, but was not needed to test the existing C ABI. A managed UI can also be added outside the core later. Replacing per-window capture with whole-desktop copying would change privacy, occlusion and window-selection semantics and requires a separate decision.

Owner-thread polling avoids application callback races in this spike. Windows still has internal capture workers. Polling is bounded and can miss intermediate frames; it returns the latest frame observed during that poll, not the globally newest possible frame. Slow consumers are handled by bounded frame retention, not an unbounded queue.

## Common Mistakes and Performance

Never return mapped GPU memory as if it were ordinary owned pixels. Never reset retained-frame accounting on restart while old consumers still own storage. Do not release a capture frame before its required texture access is complete. Preserve typed native errors without dumping window titles or account information.

`CopyResource` queues GPU work; the following CPU map can wait for it. Measure copy/map and immutable copying separately. Encoding a PNG and writing it to disk are separate costs. Capture FPS describes rendered-window delivery; neither it nor a screenshot proves decoder FPS or PS5-to-translation latency. See [ADR 0003](../adr/0003-windows-capture-c-abi-bridge.md) for the bounded spike design and validation requirements.
