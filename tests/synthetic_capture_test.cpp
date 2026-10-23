#include "companion/windows/window_capture_source.hpp"
#include <windows.h>
#include <roapi.h>
#include <wincodec.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
namespace {
unsigned phase = 0;
void check(bool value, const char* message) { if (!value) { throw std::runtime_error(message); } }
LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_PAINT) {
        PAINTSTRUCT paint; HDC dc = BeginPaint(window, &paint);
        RECT area; GetClientRect(window, &area);
        HBRUSH brush = CreateSolidBrush(RGB(20 + phase % 2, 100, 220));
        FillRect(dc, &area, brush); DeleteObject(brush); EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
void tick(HWND window) {
    ++phase;
    InvalidateRect(window, nullptr, FALSE); UpdateWindow(window);
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
    Sleep(15);
}
companion::FramePtr wait_frame(companion::windows::WindowCaptureSource& source, HWND window) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        tick(window);
        if (auto frame = source.take_latest()) { return frame; }
        if (source.state() == companion::SourceState::error) {
            std::cerr << "native_code=" << source.error_info().native_code << " stage=" << source.error_info().native_stage << " category=" << static_cast<int>(source.error_info().category) << '\n';
            break;
        }
    }
    throw std::runtime_error("Timed out waiting for synthetic frame");
}
void verify_color(const companion::Frame& frame) {
    const auto& m = frame.metadata(); const auto pixels = frame.pixels();
    const auto offset = (m.height / 2) * m.stride + (m.width / 2) * 4;
    const auto b = std::to_integer<unsigned>(pixels[offset]);
    const auto g = std::to_integer<unsigned>(pixels[offset + 1]);
    const auto r = std::to_integer<unsigned>(pixels[offset + 2]);
    check(b >= 215 && b <= 225 && g >= 95 && g <= 105 && r >= 15 && r <= 26, "Synthetic center color/readback mismatch");
}
void verify_png(const companion::Frame& frame) {
    const auto png = companion::windows::encode_png(frame);
    check(png.size() > 8 && png[0] == std::byte{137} && png[1] == std::byte{80}, "PNG signature");
    IStream* stream = nullptr; IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr; IWICBitmapFrameDecode* decoded = nullptr;
    IWICFormatConverter* converter = nullptr;
    HRESULT hr = CreateStreamOnHGlobal(nullptr, TRUE, &stream);
    if (SUCCEEDED(hr)) { hr = stream->Write(png.data(), static_cast<ULONG>(png.size()), nullptr); }
    LARGE_INTEGER zero{};
    if (SUCCEEDED(hr)) { hr = stream->Seek(zero, STREAM_SEEK_SET, nullptr); }
    if (SUCCEEDED(hr)) { hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(&factory)); }
    if (SUCCEEDED(hr)) { hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder); }
    if (SUCCEEDED(hr)) { hr = decoder->GetFrame(0, &decoded); }
    UINT width = 0, height = 0;
    if (SUCCEEDED(hr)) { hr = decoded->GetSize(&width, &height); }
    BYTE center[4]{};
    if (SUCCEEDED(hr)) { hr = factory->CreateFormatConverter(&converter); }
    if (SUCCEEDED(hr)) { hr = converter->Initialize(decoded, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom); }
    WICRect rect{static_cast<INT>(width / 2), static_cast<INT>(height / 2), 1, 1};
    if (SUCCEEDED(hr)) { hr = converter->CopyPixels(&rect, 4, 4, center); }
    if (converter) { converter->Release(); }
    if (decoded) { decoded->Release(); } if (decoder) { decoder->Release(); }
    if (factory) { factory->Release(); } if (stream) { stream->Release(); }
    check(SUCCEEDED(hr) && width == frame.metadata().width && height == frame.metadata().height, "PNG reopen dimensions");
    const auto offset = (frame.metadata().height / 2) * frame.metadata().stride + (frame.metadata().width / 2) * 4;
    for (unsigned i = 0; i < 4; ++i) { check(center[i] == std::to_integer<unsigned>(frame.pixels()[offset + i]), "PNG roundtrip center pixel"); }
}
}
int main(int argc, char** argv) {
    if (argc != 2 || std::string_view(argv[1]) != "--run") {
        std::cout << "Opt-in isolated UI test: synthetic_capture_test --run\n"; return 0;
    }
    const auto init = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(init)) { return 1; }
    WNDCLASSW type{}; type.lpfnWndProc = window_proc; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"CompanionSyntheticCapture";
    RegisterClassW(&type);
    HWND window = CreateWindowExW(0, type.lpszClassName, L"Synthetic capture test", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        30, 30, 640, 360, nullptr, nullptr, type.hInstance, nullptr);
    int result = 0;
    try {
        check(window != nullptr, "Create synthetic window");
        companion::FramePtr retained;
        {
            companion::windows::WindowCaptureSource source(reinterpret_cast<std::uintptr_t>(window));
            source.start();
            if (source.state() != companion::SourceState::running) {
                std::cerr << "start_native_code=" << source.error_info().native_code << " stage=" << source.error_info().native_stage << " category=" << static_cast<int>(source.error_info().category) << '\n';
            }
            check(source.state() == companion::SourceState::running, "Start synthetic capture");
            const auto session = source.session_id(); source.start(); check(source.session_id() == session, "Repeated start");
            retained = wait_frame(source, window); verify_color(*retained);
            auto second = wait_frame(source, window); auto third = wait_frame(source, window);
            for (int i = 0; i < 30; ++i) { tick(window); check(!source.take_latest(), "Capacity exceeded"); }
            check(source.statistics().capacity_drops > 0, "Capacity drop accounting");
            second.reset(); auto recovered = wait_frame(source, window); verify_color(*recovered);
            third.reset(); recovered.reset();
            const auto old_width = retained->metadata().width;
            SetWindowPos(window, nullptr, 30, 30, 800, 450, SWP_NOZORDER);
            auto resized = wait_frame(source, window);
            for (int i = 0; i < 100 && resized->metadata().width == old_width; ++i) { resized.reset(); resized = wait_frame(source, window); }
            check(resized->metadata().width != old_width && source.statistics().resize_drops > 0, "Resize transition");
            verify_color(*resized); verify_png(*resized); resized.reset();
            source.cancel(); check(!source.take_latest(), "Cancel delivery");
            source.start(); check(source.session_id() != session, "Restart identity");
            auto restarted = wait_frame(source, window); check(restarted->metadata().sequence_id == 1, "Restart sequence");
            restarted.reset(); DestroyWindow(window); window = nullptr;
            check(!source.take_latest() && source.state() == companion::SourceState::error && source.error_info().category == companion::SourceErrorCategory::window_closed, "Window closure");
        }
        verify_color(*retained);
        std::cout << "PASS: synthetic pixels, capacity/recovery, resize, PNG reopen, cancel/restart, closure, retained lifetime\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    if (window) { DestroyWindow(window); }
    UnregisterClassW(type.lpszClassName, type.hInstance); RoUninitialize();
    return result;
}
