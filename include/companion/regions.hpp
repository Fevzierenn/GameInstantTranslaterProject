#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
namespace companion {
struct NormalizedRegion { double x; double y; double width; double height; };
struct PixelRegion { std::size_t x; std::size_t y; std::size_t width; std::size_t height; };
// Coordinates refer to the video content, excluding borders/letterboxing.
class Regions {
public:
    void set(std::span<const NormalizedRegion> regions);
    std::vector<PixelRegion> map(std::size_t width, std::size_t height) const;
    std::uint64_t generation() const noexcept { return generation_; }
private:
    std::vector<NormalizedRegion> regions_;
    std::uint64_t generation_ = 0;
};
}
