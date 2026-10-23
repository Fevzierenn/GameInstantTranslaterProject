#include "companion/frame.hpp"
#include <limits>
#include <stdexcept>
#include <utility>

namespace companion {
Frame::Frame(FrameMetadata metadata, std::span<const std::byte> pixels)
    : metadata_(metadata), pixels_(pixels.begin(), pixels.end()) {}
std::shared_ptr<const Frame> Frame::copy(FrameMetadata metadata, std::span<const std::byte> pixels) {
    const auto max = std::numeric_limits<std::size_t>::max();
    if (metadata.width == 0 || metadata.height == 0 || metadata.width > max / 4 ||
        metadata.stride < metadata.width * 4 || metadata.stride > max / metadata.height ||
        pixels.size() != metadata.stride * metadata.height ||
        metadata.format != PixelFormat::bgra8 || metadata.color != ColorSpace::srgb_sdr ||
        (metadata.source_timestamp && (metadata.source_timestamp->time_base_numerator == 0 ||
                                     metadata.source_timestamp->time_base_denominator == 0))) {
        throw std::invalid_argument("Invalid BGRA8 SDR frame layout or timestamp");
    }
    return std::shared_ptr<const Frame>(new Frame(metadata, pixels));
}
void LatestFrameSlot::put(FramePtr frame) {
    if (!frame) { throw std::invalid_argument("Null frame"); }
    if (pending_) { ++replacements_; }
    pending_ = std::move(frame);
}
FramePtr LatestFrameSlot::take() noexcept { return std::exchange(pending_, {}); }
}
