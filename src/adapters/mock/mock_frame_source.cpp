#include "companion/mock_frame_source.hpp"
#include <algorithm>
#include "companion/session_id.hpp"
#include <limits>
#include <stdexcept>
#include <utility>
namespace companion {
void MockFrameSource::start() {
    if (state_ == SourceState::running) { return; }
    session_id_ = allocate_session_id();
    latest_.clear();
    sequence_id_ = 0;
    last_error_.clear();
    state_ = SourceState::running;
}
void MockFrameSource::stop() noexcept { latest_.clear(); state_ = SourceState::stopped; }
void MockFrameSource::cancel() noexcept { latest_.clear(); state_ = SourceState::cancelled; }
void MockFrameSource::inject_error(std::string message) {
    if (state_ != SourceState::running) { throw std::logic_error("Error injection requires running source"); }
    last_error_ = std::move(message);
    latest_.clear();
    state_ = SourceState::error;
}
bool MockFrameSource::pump() {
    if (state_ != SourceState::running) { return false; }
    auto free = std::find_if(outstanding_.begin(), outstanding_.end(), [](const auto& frame) { return frame.expired(); });
    if (free == outstanding_.end()) { ++capacity_drops_; return false; }
    if (sequence_id_ == std::numeric_limits<std::uint64_t>::max()) {
        inject_error("Sequence IDs exhausted");
        return false;
    }
    const auto sequence = sequence_id_ + 1;
    std::array<std::byte, 24> pixels{}; // 2x2 BGRA, 12-byte padded rows.
    pixels[0] = static_cast<std::byte>(sequence % 256);
    FrameMetadata metadata{session_id_, sequence, std::chrono::steady_clock::now(), 2, 2, 12,
                           PixelFormat::bgra8, ColorSpace::srgb_sdr, std::nullopt};
    auto frame = Frame::copy(metadata, pixels);
    *free = frame;
    latest_.put(std::move(frame));
    sequence_id_ = sequence;
    return true;
}
}
