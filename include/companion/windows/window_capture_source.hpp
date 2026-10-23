#pragma once
#include "companion/frame_source.hpp"
#include <array>
#include <vector>
namespace companion::windows {
struct CaptureBounds {
    std::size_t max_width = 4096;
    std::size_t max_height = 2304;
    std::size_t max_frame_bytes = 40 * 1024 * 1024;
};
struct CaptureStatistics {
    std::uint64_t received = 0, delivered = 0, replacements = 0, capacity_drops = 0;
    std::uint64_t resize_drops = 0, empty_polls = 0, errors = 0;
    double last_poll_us = 0, last_acquisition_us = 0, last_gpu_us = 0, last_immutable_copy_us = 0;
};
// Windows only. Caller initializes a WinRT apartment and keeps it alive through destruction.
// Every call/destruction uses one owner thread. WGC owns internal threads; this adapter owns none.
// Target is a specific HWND encoded as uintptr_t; no implicit target switching or reconnect.
class WindowCaptureSource final : public IFrameSource {
public:
    explicit WindowCaptureSource(std::uintptr_t window, CaptureBounds bounds = {}, std::uint32_t expected_process_id = 0);
    ~WindowCaptureSource() override;
    void start() override;
    void stop() noexcept override;
    void cancel() noexcept override;
    SourceState state() const noexcept override { return state_; }
    SourceError error_info() const noexcept override { return error_; }
    FramePtr take_latest() noexcept override;
    const CaptureStatistics& statistics() const noexcept { return statistics_; }
    std::uint64_t session_id() const noexcept { return session_id_; }
private:
    void fail(SourceError error) noexcept;
    std::uintptr_t window_;
    std::uint32_t expected_process_id_;
    CaptureBounds bounds_;
    void* bridge_ = nullptr;
    SourceState state_ = SourceState::stopped;
    SourceError error_{};
    CaptureStatistics statistics_{};
    std::uint64_t session_id_ = 0, sequence_id_ = 0;
    std::array<std::weak_ptr<const Frame>, 3> outstanding_;
};
// Encodes a retained CPU frame to bounded PNG memory; disk I/O belongs to caller.
std::vector<std::byte> encode_png(const Frame& frame);
}
