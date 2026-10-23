#define COBJMACROS
#define WIDL_using_Windows_Graphics_Capture
#define WIDL_using_Windows_Graphics_DirectX_Direct3D11
#define WIDL_using_Windows_Graphics
#define WIDL_using_Windows_Foundation
#include <initguid.h>
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.h>
#include <d3d11.h>
#include <stdlib.h>
#include <string.h>
#include "direct3d_interop_shim.h"
#include "bridge_api.h"

typedef __x_ABI_CWindows_CGraphics_CCapture_CIDirect3D11CaptureFrame CaptureFrame;
typedef __x_ABI_CWindows_CGraphics_CCapture_CIDirect3D11CaptureFramePool FramePool;
typedef __x_ABI_CWindows_CGraphics_CCapture_CIDirect3D11CaptureFramePoolStatics2 PoolFactory;
typedef __x_ABI_CWindows_CGraphics_CCapture_CIGraphicsCaptureItem CaptureItem;
typedef __x_ABI_CWindows_CGraphics_CCapture_CIGraphicsCaptureSession CaptureSession;
typedef __x_ABI_CWindows_CGraphics_CDirectX_CDirect3D11_CIDirect3DDevice WinrtDevice;
typedef __x_ABI_CWindows_CGraphics_CDirectX_CDirect3D11_CIDirect3DSurface WinrtSurface;
typedef __x_ABI_CWindows_CGraphics_CSizeInt32 CaptureSize;
#define RELEASE(p) do { if (p) { (p)->lpVtbl->Release(p); (p) = NULL; } } while (0)
#define TRY(call) do { hr = (call); if (FAILED(hr)) { goto cleanup; } } while (0)
struct WgcBridge {
    HWND window;
    DWORD owner_pid;
    size_t max_width, max_height, max_bytes;
    CaptureSize size;
    ID3D11Device* device;
    ID3D11DeviceContext* context;
    ID3D11Texture2D* staging;
    WinrtDevice* winrt_device;
    CaptureItem* item;
    FramePool* pool;
    CaptureSession* session;
    CaptureFrame* held_frame;
    WinrtSurface* held_surface;
    ID3D11Texture2D* held_texture;
    int mapped;
};
static void close_object(void* object) {
    IUnknown* unknown = (IUnknown*)object;
    __x_ABI_CWindows_CFoundation_CIClosable* closable = NULL;
    if (unknown && SUCCEEDED(IUnknown_QueryInterface(unknown, &IID___x_ABI_CWindows_CFoundation_CIClosable, (void**)&closable))) {
        closable->lpVtbl->Close(closable);
        RELEASE(closable);
    }
}
static int valid_size(WgcBridge* b, CaptureSize size) {
    return size.Width > 0 && size.Height > 0 && (size_t)size.Width <= b->max_width &&
        (size_t)size.Height <= b->max_height && (size_t)size.Width <= SIZE_MAX / 4 &&
        (size_t)size.Height <= b->max_bytes / ((size_t)size.Width * 4);
}
static int32_t classify(HRESULT hr, int* failure) {
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG) { *failure = WGC_DEVICE_LOST; }
    return (int32_t)hr;
}
static HRESULT factory(const wchar_t* name, REFIID iid, void** result) {
    HSTRING text = NULL;
    HRESULT hr = WindowsCreateString(name, (UINT32)wcslen(name), &text);
    if (SUCCEEDED(hr)) { hr = RoGetActivationFactory(text, iid, result); }
    WindowsDeleteString(text);
    return hr;
}
void wgc_release_view(WgcBridge* b) {
    if (!b) { return; }
    if (b->mapped) { ID3D11DeviceContext_Unmap(b->context, (ID3D11Resource*)b->staging, 0); b->mapped = 0; }
    RELEASE(b->held_texture);
    RELEASE(b->held_surface);
    close_object(b->held_frame);
    RELEASE(b->held_frame);
}
void wgc_close(WgcBridge* b) {
    if (!b) { return; }
    wgc_release_view(b);
    close_object(b->session); RELEASE(b->session);
    close_object(b->pool); RELEASE(b->pool);
    RELEASE(b->item); RELEASE(b->staging); RELEASE(b->winrt_device);
    RELEASE(b->context); RELEASE(b->device);
    free(b);
}
int32_t wgc_open(uintptr_t window, uint32_t expected_pid, size_t max_width, size_t max_height, size_t max_bytes, WgcBridge** result, int* failure) {
    HRESULT hr = E_FAIL;
    WgcBridge* b = NULL;
    __x_ABI_CWindows_CGraphics_CCapture_CIGraphicsCaptureSessionStatics* support = NULL;
    boolean supported = FALSE;
    DWORD owner_pid = 0;
    IGraphicsCaptureItemInterop* interop = NULL;
    PoolFactory* pool_factory = NULL;
    IDXGIDevice* dxgi = NULL;
    IInspectable* inspectable = NULL;
    *result = NULL; *failure = WGC_NATIVE;
    if (!window || !IsWindow((HWND)window)) { *failure = WGC_INVALID_TARGET; return (int32_t)E_INVALIDARG; }
    GetWindowThreadProcessId((HWND)window, &owner_pid);
    if (!owner_pid || (expected_pid && expected_pid != owner_pid)) { *failure = WGC_INVALID_TARGET; return (int32_t)E_INVALIDARG; }
    b = calloc(1, sizeof(*b));
    if (!b) { return (int32_t)E_OUTOFMEMORY; }
    b->window = (HWND)window; b->owner_pid = owner_pid; b->max_width = max_width; b->max_height = max_height; b->max_bytes = max_bytes;
    *failure = 9;
    TRY(factory(L"Windows.Graphics.Capture.GraphicsCaptureSession", &IID___x_ABI_CWindows_CGraphics_CCapture_CIGraphicsCaptureSessionStatics, (void**)&support));
    TRY(support->lpVtbl->IsSupported(support, &supported));
    if (!supported) { hr = E_NOTIMPL; goto cleanup; }
    *failure = 10;
    TRY(factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", &IID_IGraphicsCaptureItemInterop, (void**)&interop));
    *failure = 11;
    TRY(IGraphicsCaptureItemInterop_CreateForWindow(interop, b->window,
        &IID___x_ABI_CWindows_CGraphics_CCapture_CIGraphicsCaptureItem, (void**)&b->item));
    TRY(b->item->lpVtbl->get_Size(b->item, &b->size));
    if (!valid_size(b, b->size)) { *failure = WGC_BOUNDS; hr = E_INVALIDARG; goto cleanup; }
    *failure = 12;
    TRY(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        NULL, 0, D3D11_SDK_VERSION, &b->device, NULL, &b->context));
    TRY(ID3D11Device_QueryInterface(b->device, &IID_IDXGIDevice, (void**)&dxgi));
    *failure = 13;
    TRY(CreateDirect3D11DeviceFromDXGIDevice(dxgi, &inspectable));
    TRY(IInspectable_QueryInterface(inspectable, &IID___x_ABI_CWindows_CGraphics_CDirectX_CDirect3D11_CIDirect3DDevice, (void**)&b->winrt_device));
    *failure = 14;
    TRY(factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool",
        &IID___x_ABI_CWindows_CGraphics_CCapture_CIDirect3D11CaptureFramePoolStatics2, (void**)&pool_factory));
    *failure = 15;
    TRY(pool_factory->lpVtbl->CreateFreeThreaded(pool_factory, b->winrt_device,
        DirectXPixelFormat_B8G8R8A8UIntNormalized, 2, b->size, &b->pool));
    *failure = 16;
    TRY(b->pool->lpVtbl->CreateCaptureSession(b->pool, b->item, &b->session));
    *failure = 17;
    TRY(b->session->lpVtbl->StartCapture(b->session));
    *result = b; b = NULL;
cleanup:
    RELEASE(support); RELEASE(interop); RELEASE(pool_factory); RELEASE(dxgi); RELEASE(inspectable);
    wgc_close(b);
    return classify(hr, failure);
}
int32_t wgc_poll(WgcBridge* b, int readback, WgcView* view, int* failure) {
    HRESULT hr = S_OK;
    CaptureFrame* next = NULL;
    IDirect3DDxgiInterfaceAccess* access = NULL;
    CaptureSize size;
    __x_ABI_CWindows_CFoundation_CTimeSpan time;
    D3D11_TEXTURE2D_DESC desc;
    D3D11_MAPPED_SUBRESOURCE mapped;
    LARGE_INTEGER poll_begin, begin, end, frequency;
    int i;
    DWORD owner_pid = 0;
    memset(view, 0, sizeof(*view)); *failure = WGC_NATIVE;
    QueryPerformanceCounter(&poll_begin);
    wgc_release_view(b);
    if (!IsWindow(b->window)) { *failure = WGC_CLOSED; return (int32_t)HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE); }
    GetWindowThreadProcessId(b->window, &owner_pid);
    if (owner_pid != b->owner_pid) { *failure = WGC_CLOSED; return (int32_t)HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE); }
    if (IsIconic(b->window)) { return (int32_t)S_FALSE; }
    for (i = 0; i < 2; ++i) {
        TRY(b->pool->lpVtbl->TryGetNextFrame(b->pool, &next));
        if (!next) { break; }
        ++view->received;
        if (b->held_frame) { ++view->replaced; close_object(b->held_frame); RELEASE(b->held_frame); }
        b->held_frame = next; next = NULL;
    }
    if (!b->held_frame) { hr = S_FALSE; goto cleanup; }
    TRY(b->held_frame->lpVtbl->get_ContentSize(b->held_frame, &size));
    if (!valid_size(b, size)) { *failure = WGC_BOUNDS; hr = E_INVALIDARG; goto cleanup; }
    if (size.Width != b->size.Width || size.Height != b->size.Height) {
        wgc_release_view(b); RELEASE(b->staging);
        TRY(b->pool->lpVtbl->Recreate(b->pool, b->winrt_device, DirectXPixelFormat_B8G8R8A8UIntNormalized, 2, size));
        b->size = size; view->resized = 1; hr = S_FALSE; goto cleanup;
    }
    if (!readback) { hr = S_FALSE; goto cleanup; }
    TRY(b->held_frame->lpVtbl->get_SystemRelativeTime(b->held_frame, &time));
    TRY(b->held_frame->lpVtbl->get_Surface(b->held_frame, &b->held_surface));
    TRY(b->held_surface->lpVtbl->QueryInterface(b->held_surface, &IID_IDirect3DDxgiInterfaceAccess, (void**)&access));
    TRY(access->lpVtbl->GetInterface(access, &IID_ID3D11Texture2D, (void**)&b->held_texture));
    ID3D11Texture2D_GetDesc(b->held_texture, &desc);
    if (desc.Width < (UINT)size.Width || desc.Height < (UINT)size.Height || desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM) {
        hr = E_UNEXPECTED; goto cleanup;
    }
    if (!b->staging) {
        desc.Width = (UINT)size.Width; desc.Height = (UINT)size.Height;
        desc.MipLevels = 1; desc.ArraySize = 1; desc.SampleDesc.Count = 1; desc.SampleDesc.Quality = 0;
        desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ; desc.MiscFlags = 0;
        TRY(ID3D11Device_CreateTexture2D(b->device, &desc, NULL, &b->staging));
    }
    QueryPerformanceCounter(&begin); QueryPerformanceFrequency(&frequency);
    view->acquisition_us = (double)(begin.QuadPart - poll_begin.QuadPart) * 1000000.0 / (double)frequency.QuadPart;
    {
        D3D11_BOX box = {0, 0, 0, (UINT)size.Width, (UINT)size.Height, 1};
        ID3D11DeviceContext_CopySubresourceRegion(b->context, (ID3D11Resource*)b->staging, 0, 0, 0, 0,
            (ID3D11Resource*)b->held_texture, 0, &box);
    }
    TRY(ID3D11DeviceContext_Map(b->context, (ID3D11Resource*)b->staging, 0, D3D11_MAP_READ, 0, &mapped));
    b->mapped = 1;
    QueryPerformanceCounter(&end); QueryPerformanceFrequency(&frequency);
    view->gpu_us = (double)(end.QuadPart - begin.QuadPart) * 1000000.0 / (double)frequency.QuadPart;
    if (mapped.RowPitch < (size_t)size.Width * 4 || (size_t)size.Height > b->max_bytes / mapped.RowPitch) {
        *failure = WGC_BOUNDS; hr = E_INVALIDARG; goto cleanup;
    }
    view->pixels = mapped.pData; view->width = (size_t)size.Width; view->height = (size_t)size.Height;
    view->stride = mapped.RowPitch; view->source_time = time.Duration;
cleanup:
    close_object(next); RELEASE(next); RELEASE(access);
    if (hr != S_OK) { wgc_release_view(b); }
    return classify(hr, failure);
}
