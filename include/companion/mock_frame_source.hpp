#pragma once
#include "companion/frame_source.hpp"
#include <array>
#include <string>
namespace companion {
// Deterministic manual producer. All methods must run on the same owner thread.
// At most three source-created frames remain alive, including client-retained ones.
class MockFrameSource final : public IFrameSource {
public:
    MockFrameSource() = default;
    MockFrameSource(const MockFrameSource&) = delete;
    MockFrameSource& operator=(const MockFrameSource&) = delete;
    MockFrameSource(MockFrameSource&&) = delete;
    MockFrameSource& operator=(MockFrameSource&&) = delete;
    void start() override;
    void stop() noexcept override;
    void cancel() noexcept override;
    SourceState state() const noexcept override { return state_; }
    SourceError error_info() const noexcept override {
        return state_ == SourceState::error ? SourceError{SourceErrorCategory::native_failure, 0} : SourceError{};
    }
    FramePtr take_latest() noexcept override { return latest_.take(); }
    bool pump();
    void inject_error(std::string message);
    const std::string& last_error() const noexcept { return last_error_; }
    std::uint64_t session_id() const noexcept { return session_id_; }
    std::uint64_t replacements() const noexcept { return latest_.replacements(); }
    std::uint64_t capacity_drops() const noexcept { return capacity_drops_; }
private:
    SourceState state_ = SourceState::stopped;
    std::uint64_t session_id_ = 0;
    std::uint64_t sequence_id_ = 0;
    std::uint64_t capacity_drops_ = 0;
    LatestFrameSlot latest_;
    std::array<std::weak_ptr<const Frame>, 3> outstanding_;
    std::string last_error_;
};
}
