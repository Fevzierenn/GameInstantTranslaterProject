#include "companion/subtitle_preparation.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace companion {
namespace {
using Component = SubtitleComponent;
double center_distance(std::size_t a, std::size_t b, std::size_t c, std::size_t d) noexcept {
    return std::abs((static_cast<double>(a) + static_cast<double>(b)
        - static_cast<double>(c) - static_cast<double>(d)) / 2.0);
}
std::size_t vertical_gap(const Component& a, const Component& b) noexcept {
    if (a.top > b.bottom) { return a.top - b.bottom - 1; }
    if (b.top > a.bottom) { return b.top - a.bottom - 1; }
    return 0;
}
void unite(Component& a, const Component& b) noexcept {
    a.left = std::min(a.left, b.left);
    a.right = std::max(a.right, b.right);
    a.top = std::min(a.top, b.top);
    a.bottom = std::max(a.bottom, b.bottom);
    a.glyph_count += b.glyph_count;
}
}

SubtitlePreparationResult find_subtitle_bounds(std::span<const std::uint8_t> gray,
    std::size_t width, std::size_t height, SubtitlePreparationWorkspace workspace,
    SubtitlePreparationMode mode) noexcept {
    if (!width || !height || width > std::numeric_limits<std::size_t>::max() / height
        || width * height != gray.size()) { return {}; }
    const auto count = gray.size();
    if (workspace.visited.size() < count || workspace.stack.size() < count
        || workspace.components.size() < subtitle_component_capacity) {
        return {SubtitlePreparationStatus::resource_limit, {}, 0};
    }
    auto visited = workspace.visited.first(count);
    auto stack = workspace.stack.first(count);
    auto components = workspace.components.first(subtitle_component_capacity);
    const bool masked = mode == SubtitlePreparationMode::glyph_mask_v3;
    if (masked && std::count_if(gray.begin(), gray.end(), [](auto value) { return value >= 180; })
        > static_cast<std::ptrdiff_t>(count / 2)) {
        return {SubtitlePreparationStatus::no_candidate, {0, 0, width, height}, 0};
    }
    std::fill(visited.begin(), visited.end(), std::uint8_t{0});
    std::size_t component_count = 0;
    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            const auto start = y * width + x;
            if (visited[start] || gray[start] < 180) { continue; }
            visited[start] = 1;
            std::size_t queued = 1;
            stack[0] = start;
            Component c{x, x, y, y, 1};
            for (std::size_t head = 0; head < queued; ++head) {
                const auto pixel = stack[head], cx = pixel % width, cy = pixel / width;
                c.left = std::min(c.left, cx); c.right = std::max(c.right, cx);
                c.top = std::min(c.top, cy); c.bottom = std::max(c.bottom, cy);
                const auto first_x = cx ? cx - 1 : 0;
                const auto last_x = cx == width - 1 ? cx : cx + 1;
                const auto first_y = cy ? cy - 1 : 0;
                const auto last_y = cy == height - 1 ? cy : cy + 1;
                for (auto ny = first_y;; ++ny) {
                    for (auto nx = first_x;; ++nx) {
                        const auto next = ny * width + nx;
                        if (!visited[next] && gray[next] >= 180) {
                            // Each pixel is queued at most once, so capacity N
                            // suffices even for a completely bright input.
                            visited[next] = 1;
                            stack[queued++] = next;
                        }
                        if (nx == last_x) { break; }
                    }
                    if (ny == last_y) { break; }
                }
            }
            const auto cw = c.right - c.left + 1, ch = c.bottom - c.top + 1;
            if (!c.left || c.right == width - 1 || !c.top || c.bottom == height - 1
                || ch > 36 || cw > 80 || queued > 600
                || (!masked && (ch < 3 || queued < 3))) { continue; }
            const auto left = c.left < 3 ? 0 : c.left - 3;
            const auto top = c.top < 3 ? 0 : c.top - 3;
            const auto right = width - 1 - c.right < 3 ? width - 1 : c.right + 3;
            const auto bottom = height - 1 - c.bottom < 3 ? height - 1 : c.bottom + 3;
            std::size_t dark = 0, total = 0;
            for (auto yy = top;; ++yy) {
                for (auto xx = left;; ++xx) {
                    ++total;
                    if (gray[yy * width + xx] < 80) { ++dark; }
                    if (xx == right) { break; }
                }
                if (yy == bottom) { break; }
            }
            if (dark * 2 < total) { continue; }
            // Save pixel membership before grouping overwrites component slots.
            // Every flood-fill index is still available in the reused stack.
            if (masked) {
                for (std::size_t i = 0; i < queued; ++i) { visited[stack[i]] = 2; }
            }
            // Preserve tiny punctuation in the mask without allowing it to
            // anchor or extend a localized line. This also retains tiny scenery
            // meeting the same pixel rules; it is not semantic classification.
            if (ch < 3 || queued < 3) { continue; }
            if (component_count == components.size()) {
                return {SubtitlePreparationStatus::resource_limit, {}, 0};
            }
            // Temporarily reuse this field as the discovery ordinal so sorting
            // reproduces the prototype's stable left-edge ordering without an
            // allocating stable_sort or an extra workspace array.
            c.glyph_count = component_count;
            components[component_count++] = c;
        }
    }
    std::sort(components.begin(), components.begin() + component_count,
        [](const Component& a, const Component& b) {
            if (a.left != b.left) { return a.left < b.left; }
            return a.glyph_count < b.glyph_count;
        });
    // A group is written only into an already consumed component slot. No
    // separate group allocation is needed, and unread components are untouched.
    std::size_t group_count = 0;
    for (std::size_t i = 0; i < component_count; ++i) {
        auto c = components[i];
        c.glyph_count = 1;
        std::size_t group = group_count;
        for (auto j = group_count; j > 0; --j) {
            const auto& g = components[j - 1];
            const auto gap = c.left > g.right ? c.left - g.right : 0;
            if (gap <= 40 && center_distance(g.top, g.bottom, c.top, c.bottom) <= 18.0) {
                group = j - 1; break;
            }
        }
        if (group == group_count) { components[group_count++] = c; }
        else { unite(components[group], c); }
    }
    std::size_t anchor_index = group_count;
    double best_distance = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < group_count; ++i) {
        const auto& c = components[i];
        if (c.glyph_count < 2) { continue; }
        const auto distance = std::abs((static_cast<double>(c.left) + static_cast<double>(c.right)
            - static_cast<double>(width)) / 2.0);
        if (distance < best_distance) { anchor_index = i; best_distance = distance; }
    }
    if (anchor_index == group_count) {
        return {SubtitlePreparationStatus::no_candidate, {0, 0, width, height}, 0};
    }
    const auto anchor = components[anchor_index];
    std::size_t partner_index = group_count;
    auto best_gap = std::numeric_limits<std::size_t>::max();
    std::size_t best_count = 0;
    for (std::size_t i = 0; i < group_count; ++i) {
        const auto& c = components[i];
        if (i == anchor_index || c.glyph_count < 2) { continue; }
        const auto max_height = static_cast<double>(std::max(c.bottom - c.top + 1,
            anchor.bottom - anchor.top + 1));
        const auto gap = vertical_gap(c, anchor);
        const auto overlap_left = std::max(c.left, anchor.left);
        const auto overlap_right = std::min(c.right, anchor.right);
        const auto overlap = overlap_right >= overlap_left ? overlap_right - overlap_left + 1 : 0;
        const auto narrower = std::min(c.right - c.left + 1, anchor.right - anchor.left + 1);
        if (center_distance(c.top, c.bottom, anchor.top, anchor.bottom) < .6 * max_height
            || static_cast<double>(gap) > std::max(12.0, .75 * max_height)
            || static_cast<double>(overlap) < .5 * static_cast<double>(narrower)
            || center_distance(c.left, c.right, anchor.left, anchor.right)
                > std::max(24.0, .1 * static_cast<double>(width))) { continue; }
        if (gap < best_gap || (gap == best_gap && c.glyph_count > best_count)) {
            partner_index = i; best_gap = gap; best_count = c.glyph_count;
        }
    }
    auto selected = anchor;
    if (partner_index != group_count) { unite(selected, components[partner_index]); }
    const auto left = selected.left < 8 ? 0 : selected.left - 8;
    const auto top = selected.top < 8 ? 0 : selected.top - 8;
    const auto right = width - 1 - selected.right < 8 ? width - 1 : selected.right + 8;
    const auto bottom = height - 1 - selected.bottom < 8 ? height - 1 : selected.bottom + 8;
    if (masked) {
        std::size_t bright = 0;
        for (auto y = top; y <= bottom; ++y) {
            for (auto x = left; x <= right; ++x) { bright += gray[y * width + x] >= 180; }
        }
        if (bright > (right - left + 1) * (bottom - top + 1) / 2) {
            return {SubtitlePreparationStatus::no_candidate, {0, 0, width, height}, 0};
        }
    }
    return {SubtitlePreparationStatus::candidate,
        {left, top, right - left + 1, bottom - top + 1}, partner_index == group_count ? 1u : 2u};
}

bool render_subtitle_candidate(std::span<const std::uint8_t> gray,
    std::size_t width, std::size_t height, const SubtitlePreparationResult& preparation,
    std::span<const std::uint8_t> membership, SubtitlePreparationMode mode,
    std::span<std::uint8_t> output) noexcept {
    const auto& bounds = preparation.bounds;
    if (!width || !height || width > std::numeric_limits<std::size_t>::max() / height
        || gray.size() != width * height || preparation.status != SubtitlePreparationStatus::candidate
        || !bounds.width || !bounds.height || bounds.x >= width || bounds.y >= height
        || bounds.width > width - bounds.x || bounds.height > height - bounds.y
        || output.size() != bounds.width * bounds.height
        || (mode == SubtitlePreparationMode::glyph_mask_v3 && membership.size() < gray.size())) { return false; }
    for (std::size_t y = 0; y < bounds.height; ++y) {
        for (std::size_t x = 0; x < bounds.width; ++x) {
            const auto index = (bounds.y + y) * width + bounds.x + x;
            if (mode == SubtitlePreparationMode::glyph_mask_v3) {
                // Preserve original edge context within exactly one pixel of
                // accepted components, without admitting distant scenery or
                // allocating a second mask. The halo never extends the union.
                const auto first_y = y ? bounds.y + y - 1 : bounds.y;
                const auto last_y = y + 1 == bounds.height ? bounds.y + y : bounds.y + y + 1;
                const auto first_x = x ? bounds.x + x - 1 : bounds.x;
                const auto last_x = x + 1 == bounds.width ? bounds.x + x : bounds.x + x + 1;
                bool retained = false;
                for (auto yy = first_y; yy <= last_y; ++yy) {
                    for (auto xx = first_x; xx <= last_x; ++xx) {
                        retained = retained || membership[yy * width + xx] == 2;
                    }
                }
                output[y * bounds.width + x] = retained ? 255 - gray[index] : 255;
            } else { output[y * bounds.width + x] = gray[index]; }
        }
    }
    return true;
}
}
