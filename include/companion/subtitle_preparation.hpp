#pragma once
#include "companion/regions.hpp"
#include <cstddef>
#include <cstdint>
#include <span>

namespace companion {
enum class SubtitlePreparationStatus { candidate, no_candidate, invalid_input, resource_limit };

// Inclusive component bounds. The workspace is caller-owned and may be reused
// after the call. The helper keeps no references and performs no allocation.
struct SubtitleComponent {
    std::size_t left{}, right{}, top{}, bottom{}, glyph_count{};
};
inline constexpr std::size_t subtitle_component_capacity = 4096;
struct SubtitlePreparationWorkspace {
    std::span<std::uint8_t> visited;
    std::span<std::size_t> stack;
    std::span<SubtitleComponent> components;
};
struct SubtitlePreparationResult {
    SubtitlePreparationStatus status = SubtitlePreparationStatus::invalid_input;
    PixelRegion bounds{}; // Relative to the supplied grayscale region.
    std::size_t line_count{};
};

// Fixed bright_components_two_centered_lines_gray_psm6_v2 localization only.
// Packed grayscale must contain exactly width*height bytes. Workspace spans
// must be disjoint from gray and one another: visited/stack each need N items,
// components needs subtitle_component_capacity items. The owner must charge
// these buffers and any output crop to its shared memory budget before calling.
// no_candidate is uncertainty, not evidence of an empty subtitle: bounds is the
// entire input for the frozen full-ROI recognition fallback. resource_limit
// never returns a silently truncated candidate. Safe from any thread provided
// the caller exclusively owns the mutable workspace during the call.
[[nodiscard]] SubtitlePreparationResult find_subtitle_bounds(
    std::span<const std::uint8_t> gray, std::size_t width, std::size_t height,
    SubtitlePreparationWorkspace workspace) noexcept;
}
