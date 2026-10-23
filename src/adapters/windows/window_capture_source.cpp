#include "companion/windows/window_capture_source.hpp"
#include "companion/session_id.hpp"
#include "bridge_api.h"
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <limits>
#include <stdexcept>
namespace companion::windows {
namespace {
SourceError native_error(std::int32_t code, int failure) noexcept {
    auto category = SourceErrorCategory::native_failure;
    if (failure == WGC_INVALID_TARGET) { category = SourceErrorCategory::invalid_target; }
    // RO_E_CLOSED is absent from some MinGW winerror.h releases.
    else if (failure == WGC_CLOSED || code == static_cast<std::int32_t>(0x80000013u)) { category = SourceErrorCategory::window_closed; }
    else if (failure == WGC_BOUNDS) { category = SourceErrorCategory::bounds; }
    else if (failure == WGC_DEVICE_LOST) { category = SourceErrorCategory::device_lost; }
    else if (code == static_cast<std::int32_t>(E_ACCESSDENIED)) { category = SourceErrorCategory::access_denied; }
    else if (code == static_cast<std::int32_t>(E_NOTIMPL) || code == static_cast<std::int32_t>(E_NOINTERFACE) || code == static_cast<std::int32_t>(REGDB_E_CLASSNOTREG)) { category = SourceErrorCategory::unsupported; }
    else if (code == static_cast<std::int32_t>(E_OUTOFMEMORY)) { category = SourceErrorCategory::allocation; }
    return {category, code, failure >= 9 ? static_cast<std::uint32_t>(failure) : 0};
}
double microseconds(std::chrono::steady_clock::duration elapsed) {
    return std::chrono::duration<double, std::micro>(elapsed).count();
}
template<class T> struct ComOwner {
    T* value = nullptr;
    ~ComOwner() { if (value) { value->Release(); } }
};
void require(HRESULT hr) { if (FAILED(hr)) { throw std::runtime_error("PNG encoding failed"); } }
}
WindowCaptureSource::WindowCaptureSource(std::uintptr_t window, CaptureBounds bounds, std::uint32_t expected_process_id)
    : window_(window), expected_process_id_(expected_process_id), bounds_(bounds) {}
WindowCaptureSource::~WindowCaptureSource() { stop(); }
void WindowCaptureSource::fail(SourceError error) noexcept {
    wgc_close(static_cast<WgcBridge*>(bridge_)); bridge_ = nullptr;
    error_ = error; state_ = SourceState::error; ++statistics_.errors;
}
void WindowCaptureSource::start() {
    if (state_ == SourceState::running) { return; }
    stop(); error_ = {}; sequence_id_ = 0;
    try {
        session_id_ = allocate_session_id();
        if (!bounds_.max_width || !bounds_.max_height || !bounds_.max_frame_bytes) {
            fail({SourceErrorCategory::bounds, static_cast<std::int32_t>(E_INVALIDARG)}); return;
        }
        WgcBridge* bridge = nullptr;
        int failure = WGC_NATIVE;
        const auto code = wgc_open(window_, expected_process_id_, bounds_.max_width, bounds_.max_height, bounds_.max_frame_bytes, &bridge, &failure);
        if (code < 0) { fail(native_error(code, failure)); return; }
        bridge_ = bridge; state_ = SourceState::running;
    } catch (const std::bad_alloc&) { fail({SourceErrorCategory::allocation, static_cast<std::int32_t>(E_OUTOFMEMORY)}); }
    catch (...) { fail({SourceErrorCategory::native_failure, static_cast<std::int32_t>(E_FAIL)}); }
}
void WindowCaptureSource::stop() noexcept {
    wgc_close(static_cast<WgcBridge*>(bridge_)); bridge_ = nullptr; state_ = SourceState::stopped;
}
void WindowCaptureSource::cancel() noexcept { stop(); state_ = SourceState::cancelled; }
FramePtr WindowCaptureSource::take_latest() noexcept {
    if (state_ != SourceState::running) { return {}; }
    try {
        auto free = std::find_if(outstanding_.begin(), outstanding_.end(), [](const auto& frame) { return frame.expired(); });
        WgcView view{};
        int failure = WGC_NATIVE;
        const auto begin = std::chrono::steady_clock::now();
        const auto code = wgc_poll(static_cast<WgcBridge*>(bridge_), free != outstanding_.end(), &view, &failure);
        statistics_.last_poll_us = microseconds(std::chrono::steady_clock::now() - begin);
        statistics_.last_acquisition_us = view.acquisition_us;
        statistics_.last_gpu_us = view.gpu_us;
        statistics_.last_immutable_copy_us = 0;
        statistics_.received += view.received;
        statistics_.replacements += view.replaced;
        statistics_.resize_drops += view.resized;
        if (free == outstanding_.end()) { statistics_.capacity_drops += view.received - view.replaced - view.resized; }
        if (code < 0) { fail(native_error(code, failure)); return {}; }
        if (!view.pixels) { ++statistics_.empty_polls; return {}; }
        if (sequence_id_ == std::numeric_limits<std::uint64_t>::max()) {
            fail({SourceErrorCategory::native_failure, static_cast<std::int32_t>(E_UNEXPECTED)}); return {};
        }
        // Host acquisition timestamp samples poll entry, before GPU readback. WGC PTS is host-relative 100 ns.
        FrameMetadata metadata{session_id_, sequence_id_ + 1, begin, view.width, view.height, view.stride,
            PixelFormat::bgra8, ColorSpace::srgb_sdr, SourceTimestamp{view.source_time, 1, 10000000}};
        const auto copy_begin = std::chrono::steady_clock::now();
        auto frame = Frame::copy(metadata, {reinterpret_cast<const std::byte*>(view.pixels), view.stride * view.height});
        statistics_.last_immutable_copy_us = microseconds(std::chrono::steady_clock::now() - copy_begin);
        wgc_release_view(static_cast<WgcBridge*>(bridge_));
        *free = frame; ++sequence_id_; ++statistics_.delivered;
        return frame;
    } catch (const std::bad_alloc&) { fail({SourceErrorCategory::allocation, static_cast<std::int32_t>(E_OUTOFMEMORY)}); }
    catch (...) { fail({SourceErrorCategory::native_failure, static_cast<std::int32_t>(E_FAIL)}); }
    return {};
}
std::vector<std::byte> encode_png(const Frame& frame) {
    const auto& m = frame.metadata();
    if (m.width > 4096 || m.height > 2304 || m.stride > UINT_MAX || frame.pixels().size() > 40 * 1024 * 1024) {
        throw std::invalid_argument("PNG input exceeds capture bounds");
    }
    ComOwner<IWICImagingFactory> factory;
    ComOwner<IStream> stream;
    ComOwner<IWICBitmapEncoder> encoder;
    ComOwner<IWICBitmapFrameEncode> output;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
        reinterpret_cast<void**>(&factory.value)));
    require(CreateStreamOnHGlobal(nullptr, TRUE, &stream.value));
    require(factory.value->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder.value));
    require(encoder.value->Initialize(stream.value, WICBitmapEncoderNoCache));
    require(encoder.value->CreateNewFrame(&output.value, nullptr));
    require(output.value->Initialize(nullptr));
    require(output.value->SetSize(static_cast<UINT>(m.width), static_cast<UINT>(m.height)));
    auto format = GUID_WICPixelFormat32bppBGRA;
    require(output.value->SetPixelFormat(&format));
    if (!IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) { throw std::runtime_error("PNG pixel format unsupported"); }
    require(output.value->WritePixels(static_cast<UINT>(m.height), static_cast<UINT>(m.stride),
        static_cast<UINT>(frame.pixels().size()), reinterpret_cast<BYTE*>(const_cast<std::byte*>(frame.pixels().data()))));
    require(output.value->Commit()); require(encoder.value->Commit());
    STATSTG stat{}; require(stream.value->Stat(&stat, STATFLAG_NONAME));
    if (stat.cbSize.QuadPart > 64 * 1024 * 1024) { throw std::runtime_error("PNG output exceeds bound"); }
    std::vector<std::byte> bytes(static_cast<std::size_t>(stat.cbSize.QuadPart));
    LARGE_INTEGER zero{}; require(stream.value->Seek(zero, STREAM_SEEK_SET, nullptr));
    ULONG read = 0;
    require(stream.value->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read));
    if (read != bytes.size()) { throw std::runtime_error("PNG output truncated"); }
    return bytes;
}
}
