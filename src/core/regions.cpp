#include "companion/regions.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace companion {
void Regions::set(std::span<const NormalizedRegion> regions) {
    if (regions.size() > 3) { throw std::invalid_argument("At most three regions"); }
    for (const auto& r : regions) {
        if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.width) ||
            !std::isfinite(r.height) || r.x < 0 || r.y < 0 || r.width <= 0 || r.height <= 0 ||
            r.x > 1 || r.y > 1 || r.width > 1 - r.x || r.height > 1 - r.y) {
            throw std::invalid_argument("Invalid normalized region");
        }
    }
    if (generation_ == std::numeric_limits<std::uint64_t>::max()) { throw std::overflow_error("Region generation exhausted"); }
    regions_.assign(regions.begin(), regions.end());
    ++generation_;
}
std::vector<PixelRegion> Regions::map(std::size_t width, std::size_t height) const {
    if (!width || !height) { throw std::invalid_argument("Empty video content"); }
    std::vector<PixelRegion> result;
    for (const auto& r : regions_) {
        // Long double avoids rounding size_t maximum above its valid conversion range.
        const auto edge = [](long double value, std::size_t extent, bool end) {
            const long double scaled = value * static_cast<long double>(extent);
            if (scaled >= static_cast<long double>(extent)) { return extent; }
            return static_cast<std::size_t>(end ? std::ceil(scaled) : std::floor(scaled));
        };
        const auto x = edge(r.x, width, false);
        const auto y = edge(r.y, height, false);
        const auto right = edge(std::min(1.0L, static_cast<long double>(r.x) + r.width), width, true);
        const auto bottom = edge(std::min(1.0L, static_cast<long double>(r.y) + r.height), height, true);
        result.push_back({x, y, right - x, bottom - y});
    }
    return result;
}
}
