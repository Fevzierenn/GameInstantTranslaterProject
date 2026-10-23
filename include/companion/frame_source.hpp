#pragma once
#include "companion/frame.hpp"
namespace companion {
enum class SourceErrorCategory { none, invalid_target, unsupported, access_denied, window_closed, device_lost, bounds, allocation, native_failure };
struct SourceError {
    SourceErrorCategory category = SourceErrorCategory::none;
    std::int32_t native_code = 0;
    std::uint32_t native_stage = 0;
};
enum class SourceState { stopped, running, cancelled, error };
class IFrameSource {
public:
    IFrameSource(const IFrameSource&) = delete;
    IFrameSource& operator=(const IFrameSource&) = delete;
    IFrameSource(IFrameSource&&) = delete;
    IFrameSource& operator=(IFrameSource&&) = delete;
    virtual ~IFrameSource() = default;
    // Single owner thread for all calls. Pull-only delivery: no application-owned callbacks or workers.
    // start while running is a no-op. Every other start creates a fresh session.
    virtual void start() = 0;
    // Synchronous; clears pending work, preserves client-retained frames.
    virtual void stop() noexcept = 0;
    virtual void cancel() noexcept = 0;
    virtual SourceState state() const noexcept = 0;
    virtual SourceError error_info() const noexcept { return {}; }
    virtual FramePtr take_latest() noexcept = 0;
protected:
    IFrameSource() = default;
};
}
