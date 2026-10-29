#pragma once
#include "companion/regions.hpp"
#include <cstddef>
#include <cstdint>
#include <span>

namespace companion {
enum class SubtitlePreparationStatus { candidate, no_candidate, invalid_input, resource_limit };
enum class SubtitlePreparationMode { glyph_union_v2, glyph_mask_v3 };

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

// Fixed bright-components/two-centered-lines localization at 1080p scale.
// Packed grayscale must contain exactly width*height bytes. Workspace spans
// must be disjoint from gray and one another: visited/stack each need N items,
// components needs subtitle_component_capacity items. The owner must charge
// these buffers and any output crop to its shared memory budget before calling.
// no_candidate is uncertainty, not evidence of an empty subtitle: bounds is the
// entire input for the frozen full-ROI recognition fallback. resource_limit
// never returns a silently truncated candidate. Safe from any thread provided
// the caller exclusively owns the mutable workspace during the call.
// v3 additionally rejects bright-majority input/candidate rasters and records
// accepted threshold-component membership as visited==2 for the renderer below.
// Interior components passing the existing upper-size/dark-surround rules are
// retained even when too small to anchor or extend the selected line union.
// It is a bounded bright-on-dark experiment, not a general text detector.
[[nodiscard]] SubtitlePreparationResult find_subtitle_bounds(
    std::span<const std::uint8_t> gray, std::size_t width, std::size_t height,
    SubtitlePreparationWorkspace workspace,
    SubtitlePreparationMode mode = SubtitlePreparationMode::glyph_union_v2) noexcept;

// Render one validated candidate without allocating. v2 copies original gray;
// v3 retains inverted original gray within accepted threshold-connected pixels
// and a fixed one-pixel Chebyshev halo, writing all other pixels white. The halo
// is clipped to the selected union and never changes localization or dimensions.
// Membership must come from the same exclusive workspace/call, before reuse.
// Tiny retained pixels survive only inside the independently selected bounds;
// the algorithm cannot classify arbitrary punctuation or guarantee completeness.
// The owner must reserve the complete output before calling. Invalid arguments
// return false without writing. Full-ROI fallback remains the original pixels.
[[nodiscard]] bool render_subtitle_candidate(std::span<const std::uint8_t> gray,
    std::size_t width, std::size_t height, const SubtitlePreparationResult& preparation,
    std::span<const std::uint8_t> membership, SubtitlePreparationMode mode,
    std::span<std::uint8_t> output) noexcept;
}
