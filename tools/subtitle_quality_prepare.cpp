#include "companion/subtitle_preparation.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

// Offline, caller-owned buffers only. This deliberately calls the production
// helper; it does not emulate or modify its algorithm or infer empty subtitles.
int main(int argc, char** argv) {
    try {
        auto mode = companion::SubtitlePreparationMode::glyph_union_v2;
        if (argc == 5 && std::string(argv[3]) == "--profile") {
            const std::string profile(argv[4]);
            if (profile == "glyph_mask_v3") { mode = companion::SubtitlePreparationMode::glyph_mask_v3; }
            else if (profile != "glyph_union_v2") { throw std::runtime_error("profile"); }
        } else if (argc != 3) { throw std::runtime_error("arguments"); }
        if (std::filesystem::exists(argv[2])) { throw std::runtime_error("output_exists"); }
        std::ifstream input(argv[1], std::ios::binary);
        std::string magic;
        std::size_t width{}, height{}, maximum{};
        input >> magic >> width >> height >> maximum;
        if (magic != "P5" || maximum != 255 || !width || !height ||
            width > 1920 || height > 1080 || input.get() != '\n') {
            throw std::runtime_error("input");
        }
        const auto size = width * height;
        constexpr std::size_t budget = 20 * 1024 * 1024;
        constexpr auto component_bytes = companion::subtitle_component_capacity * sizeof(companion::SubtitleComponent);
        // Include the raw image, scratch and worst-case output image.
        if (size > (budget - component_bytes) / (3 + sizeof(std::size_t))) {
            throw std::runtime_error("budget");
        }
        std::vector<std::uint8_t> gray(size), visited(size);
        std::vector<std::size_t> stack(size);
        std::vector<companion::SubtitleComponent> components(companion::subtitle_component_capacity);
        input.read(reinterpret_cast<char*>(gray.data()), static_cast<std::streamsize>(size));
        if (input.gcount() != static_cast<std::streamsize>(size) || input.peek() != std::char_traits<char>::eof()) {
            throw std::runtime_error("extent");
        }
        const auto result = companion::find_subtitle_bounds(gray, width, height, {visited, stack, components}, mode);
        const bool candidate = result.status == companion::SubtitlePreparationStatus::candidate;
        if (!candidate && result.status != companion::SubtitlePreparationStatus::no_candidate) {
            throw std::runtime_error("preparation");
        }
        const auto bounds = candidate ? result.bounds : companion::PixelRegion{0, 0, width, height};
        if (!bounds.width || !bounds.height || bounds.x >= width || bounds.y >= height ||
            bounds.width > width - bounds.x || bounds.height > height - bounds.y) {
            throw std::runtime_error("bounds");
        }
        std::vector<std::uint8_t> rendered(bounds.width * bounds.height);
        if (candidate) {
            if (!companion::render_subtitle_candidate(gray, width, height, result, visited, mode, rendered)) {
                throw std::runtime_error("render");
            }
        } else { std::copy(gray.begin(), gray.end(), rendered.begin()); }
        std::ofstream output(argv[2], std::ios::binary | std::ios::trunc);
        output << "P5\n" << bounds.width << ' ' << bounds.height << "\n255\n";
        output.write(reinterpret_cast<const char*>(rendered.data()), static_cast<std::streamsize>(rendered.size()));
        output.close();
        if (!output) { throw std::runtime_error("output"); }
        std::cout << "{\"candidate\":" << (candidate ? "true" : "false")
            << ",\"x\":" << bounds.x << ",\"y\":" << bounds.y
            << ",\"width\":" << bounds.width << ",\"height\":" << bounds.height
            << ",\"lines\":" << result.line_count << "}\n";
        return 0;
    } catch (...) {
        std::cerr << "offline_preparation_failed\n";
        return 1;
    }
}
