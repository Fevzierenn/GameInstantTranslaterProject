#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace companion {
enum class PixelFormat { bgra8 };
enum class ColorSpace { srgb_sdr };
struct SourceTimestamp {
    std::int64_t pts;
    std::uint32_t time_base_numerator;
    std::uint32_t time_base_denominator;
};
struct FrameMetadata {
    std::uint64_t session_id;
    std::uint64_t sequence_id;
    std::chrono::steady_clock::time_point acquired_at;
    std::size_t width;
    std::size_t height;
    std::size_t stride;
    PixelFormat format = PixelFormat::bgra8;
    ColorSpace color = ColorSpace::srgb_sdr;
    std::optional<SourceTimestamp> source_timestamp;
};
// Copies input: no writable caller alias escapes into an immutable frame.
class Frame final {
public:
    static std::shared_ptr<const Frame> copy(FrameMetadata metadata, std::span<const std::byte> pixels);
    const FrameMetadata& metadata() const noexcept { return metadata_; }
    std::span<const std::byte> pixels() const noexcept { return pixels_; }
private:
    Frame(FrameMetadata metadata, std::span<const std::byte> pixels);
    const FrameMetadata metadata_;
    const std::vector<std::byte> pixels_;
};
using FramePtr = std::shared_ptr<const Frame>;
// Single owner thread, capacity one. Counters survive clear().
class LatestFrameSlot {
public:
    void put(FramePtr frame);
    FramePtr take() noexcept;
    void clear() noexcept { pending_.reset(); }
    std::uint64_t replacements() const noexcept { return replacements_; }
private:
    FramePtr pending_;
    std::uint64_t replacements_ = 0;
};
}
