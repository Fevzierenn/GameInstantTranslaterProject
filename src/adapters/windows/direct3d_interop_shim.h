#pragma once
// Minimal declarations from Microsoft's windows.graphics.directx.direct3d11.interop.h.
// Provenance: microsoft/win32metadata, revision 2f767671802301cf043c717d66bf004ed7863487,
// generation/WinSDK/RecompiledIdlHeaders/um/windows.graphics.directx.direct3d11.interop.h
// Source blob: 69bb820f9cb50721e5ac3adfe7216661e3dec086.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Only used when the installed SDK lacks that header; no system headers are modified.
#if __has_include(<windows.graphics.directx.direct3d11.interop.h>)
#include <windows.graphics.directx.direct3d11.interop.h>
#else
#include <inspectable.h>
#include <dxgi.h>
HRESULT WINAPI CreateDirect3D11DeviceFromDXGIDevice(IDXGIDevice* dxgi_device, IInspectable** graphics_device);
#endif
// Microsoft exposes the native access interface only to C++; this is its C vtable.
#ifndef __cplusplus
DEFINE_GUID(IID_IDirect3DDxgiInterfaceAccess, 0xa9b3d012, 0x3df2, 0x4ee3, 0xb8, 0xd1, 0x86, 0x95, 0xf4, 0x57, 0xd3, 0xc1);
typedef struct IDirect3DDxgiInterfaceAccess IDirect3DDxgiInterfaceAccess;
typedef struct IDirect3DDxgiInterfaceAccessVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(IDirect3DDxgiInterfaceAccess*, REFIID, void**);
    ULONG (STDMETHODCALLTYPE* AddRef)(IDirect3DDxgiInterfaceAccess*);
    ULONG (STDMETHODCALLTYPE* Release)(IDirect3DDxgiInterfaceAccess*);
    HRESULT (STDMETHODCALLTYPE* GetInterface)(IDirect3DDxgiInterfaceAccess*, REFIID, void**);
} IDirect3DDxgiInterfaceAccessVtbl;
struct IDirect3DDxgiInterfaceAccess { const IDirect3DDxgiInterfaceAccessVtbl* lpVtbl; };
#endif
