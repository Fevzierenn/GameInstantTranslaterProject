# Third-Party Notices

## Windows Direct3D11 Interop Declarations

The Windows capture adapter's narrow compatibility shim derives public ABI declarations from Microsoft's `windows.graphics.directx.direct3d11.interop.h`:

- Repository: `microsoft/win32metadata`
- Revision: `2f767671802301cf043c717d66bf004ed7863487`
- Path: `generation/WinSDK/RecompiledIdlHeaders/um/windows.graphics.directx.direct3d11.interop.h`
- Source blob: `69bb820f9cb50721e5ac3adfe7216661e3dec086`
- Original notice: Copyright (c) Microsoft Corporation. All rights reserved.
- [Pinned source](https://github.com/microsoft/win32metadata/blob/2f767671802301cf043c717d66bf004ed7863487/generation/WinSDK/RecompiledIdlHeaders/um/windows.graphics.directx.direct3d11.interop.h)

The shim supplies only the missing device-bridge declaration and C-compatible `IDirect3DDxgiInterfaceAccess` interface declaration. Attribution is retained in the source. Installed Windows/MinGW headers and runtime libraries are not modified or vendored.

## chiaki-ng

chiaki-ng remains a separately installed, unmodified application. No chiaki-ng source or binaries are redistributed by this repository. Preserve its upstream notices and applicable source obligations if future work introduces a fork or redistribution; see [the research note](docs/task-1-evidence.md).
