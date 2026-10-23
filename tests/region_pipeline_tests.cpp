#include "companion/region_pipeline.hpp"
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace companion;
namespace {
void check(bool value, const char* message) { if (!value) { throw std::runtime_error(message); } }
template<class F> void rejects(F action) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Invalid input accepted");
}
FramePtr frame(std::uint64_t sequence, int milliseconds, unsigned value = 0,
               std::size_t width = 10, std::size_t height = 10, std::uint64_t session = 7,
               std::size_t padding = 0, unsigned alpha = 0) {
    const auto stride = width * 4 + padding;
    std::vector<std::byte> pixels(stride * height, std::byte{221});
    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            for (std::size_t c = 0; c < 3; ++c) { pixels[y * stride + x * 4 + c] = std::byte(value); }
            pixels[y * stride + x * 4 + 3] = std::byte(alpha);
        }
    }
    return Frame::copy({session, sequence, std::chrono::steady_clock::time_point{} + std::chrono::milliseconds(milliseconds),
        width, height, stride, PixelFormat::bgra8, ColorSpace::srgb_sdr, SourceTimestamp{-8, 1, 90000}}, pixels);
}
RegionConfiguration configuration(std::size_t width = 10, std::size_t height = 10, std::size_t count = 1) {
    return {7, width, height, {0, 0, 1, 1}, std::vector<NormalizedRegion>(count, {0, 0, 1, 1})};
}
void geometry() {
    auto source = frame(1, 0, 42, 10, 8, 7, 12);
    auto crop = crop_frame(*source, {2, 3, 8, 5});
    check(crop->metadata().stride == 32 && crop->pixels().size() == 160, "Packed crop");
    check(crop->metadata().session_id == 7 && crop->metadata().sequence_id == 1 &&
          crop->metadata().source_timestamp->pts == -8 && crop->metadata().acquired_at == source->metadata().acquired_at,
          "Crop metadata");
    source.reset();
    check(crop->pixels()[0] == std::byte{42}, "Retained crop lifetime");
    for (auto bounds : std::array{PixelRegion{0,0,0,1}, PixelRegion{10,0,1,1}, PixelRegion{0,8,1,1},
        PixelRegion{0,0,std::numeric_limits<std::size_t>::max(),1}, PixelRegion{0,0,1,6}}) {
        rejects([&] { crop_frame(*crop, bounds); });
    }
    {
        auto patterned = frame(2, 100, 0, 4, 3, 7, 8);
        std::vector<std::byte> pixels(patterned->pixels().begin(), patterned->pixels().end());
        for (std::size_t y = 0; y < 3; ++y) {
            for (std::size_t x = 0; x < 4; ++x) {
                pixels[y * patterned->metadata().stride + x * 4] = std::byte(y * 10 + x);
            }
        }
        auto owned = Frame::copy(patterned->metadata(), pixels);
        auto selected = crop_frame(*owned, {1, 1, 3, 2});
        check(selected->pixels()[0] == std::byte{11} && selected->pixels()[8] == std::byte{13} &&
              selected->pixels()[12] == std::byte{21} && selected->pixels()[20] == std::byte{23},
              "Nonuniform padded rows and crop offsets");
    }
    RegionPipeline pipeline;
    auto config = configuration(10, 8);
    config.content = {0.2, 0.25, 0.6, 0.5};
    pipeline.configure(config);
    pipeline.process(*frame(1, 0, 42, 10, 8));
    pipeline.process(*frame(2, 100, 42, 10, 8));
    auto updates = pipeline.process(*frame(3, 300, 42, 10, 8));
    check(updates.size() == 1 && updates[0].source_bounds.x == 2 && updates[0].source_bounds.y == 2 &&
          updates[0].source_bounds.width == 6 && updates[0].source_bounds.height == 4, "Content offset");
    const auto generation = pipeline.generation();
    auto bad = config; bad.regions.resize(4, {0,0,1,1});
    rejects([&] { pipeline.configure(bad); });
    bad = configuration(4096, 2304, 3);
    rejects([&] { pipeline.configure(bad); });
    bad = configuration(4097, 1);
    rejects([&] { pipeline.configure(bad); });
    bad = config; bad.content.x = std::numeric_limits<double>::quiet_NaN();
    rejects([&] { pipeline.configure(bad); });
    check(pipeline.configured() && pipeline.generation() == generation, "Transactional configure");
    pipeline.reset();
    check(!pipeline.configured() && pipeline.generation() == generation, "Reset identity");
    pipeline.configure(configuration(10,10,0));
    check(pipeline.generation() > generation && pipeline.process(*frame(4,400)).empty(), "Empty configuration");
}
void detector() {
    RegionPipeline p; p.configure(configuration());
    check(p.process(*frame(1,0)).empty(), "First sample");
    check(p.process(*frame(2,100)).empty(), "Not stable yet");
    check(p.process(*frame(3,300)).size() == 1, "Initial stable output");
    check(p.process(*frame(4,400,0,10,10,7,8,255)).empty(), "Alpha and padding ignored");
    check(p.process(*frame(5,500,15)).empty(), "Subthreshold noise");
    check(p.process(*frame(6,600,16)).empty(), "Material change restarts");
    check(p.process(*frame(7,700,16)).empty(), "Change needs stability");
    check(p.process(*frame(8,900,16)).size() == 1, "Stable B");
    p.process(*frame(9,1000)); p.process(*frame(10,1100));
    check(p.process(*frame(11,1300)).size() == 1, "A B A");
    p.configure(configuration());
    for (int i = 0; i < 12; ++i) {
        check(p.process(*frame(static_cast<unsigned>(i+1), i*100, static_cast<unsigned>(i*8))).empty(),
              "Fixed anchor prevents slow drift stabilization");
    }
    p.configure(configuration());
    p.process(*frame(1,0)); p.process(*frame(2,100));
    check(p.process(*frame(2,400)).empty(), "Duplicate sequence");
    check(p.process(*frame(3,50)).empty(), "Backward timestamp");
    check(p.process(*frame(4,300)).size() == 1, "Stale frames did not change state");
    p.configure(configuration());
    p.process(*frame(1,0)); p.process(*frame(2,100));
    check(p.process(*frame(3,1000)).empty(), "Gap restarts");
    p.process(*frame(4,1100));
    check(p.process(*frame(5,1300)).size() == 1, "Gap stable output");
    check(p.process(*frame(6,1400,0,10,10,8)).empty() && !p.configured(), "Session invalidates");
    p.configure(configuration());
    check(p.process(*frame(1,0,0,11)).empty() && !p.configured(), "Resize invalidates");
}
void thresholds_and_independence() {
    ChangeSettings settings; settings.changed_fraction = 0.015;
    RegionPipeline p(settings); p.configure(configuration());
    p.process(*frame(1,0)); p.process(*frame(2,100)); p.process(*frame(3,300));
    const auto changed = [](std::uint64_t seq, int time, std::size_t count) {
        auto original = frame(seq,time);
        std::vector<std::byte> data(original->pixels().begin(), original->pixels().end());
        for (std::size_t i = 0; i < count; ++i) { data.at(i * 4) = std::byte{16}; }
        return Frame::copy(original->metadata(), data);
    };
    check(p.process(*changed(4,400,1)).empty(), "Fraction rounds up");
    check(p.process(*changed(5,500,2)).empty(), "Small local edit starts");
    p.process(*changed(6,600,2));
    check(p.process(*changed(7,800,2)).size() == 1, "Exact local RGB threshold");
    auto config = configuration(10,10,2);
    config.regions = {{0,0,0.5,1}, {0.5,0,0.5,1}};
    p.configure(config);
    p.process(*frame(1,0)); p.process(*frame(2,100));
    check(p.process(*frame(3,300)).size() == 2, "Independent initial regions");
    p.process(*changed(4,400,2)); p.process(*changed(5,500,2));
    auto result = p.process(*changed(6,700,2));
    check(result.size() == 1 && result[0].region_index == 0, "Independent region update");
}
void integer_threshold() {
    RegionPipeline p; p.configure(configuration(1000,1));
    p.process(*frame(1,0,0,1000,1)); p.process(*frame(2,100,0,1000,1));
    p.process(*frame(3,300,0,1000,1));
    for (int i = 0; i < 3; ++i) {
        auto original = frame(static_cast<unsigned>(4+i),400+i*150,0,1000,1);
        std::vector<std::byte> data(original->pixels().begin(),original->pixels().end());
        data[0] = std::byte{16};
        const auto result = p.process(*Frame::copy(original->metadata(),data));
        check(result.size() == (i == 2 ? 1U : 0U), "1000 pixels times 0.001 requires exactly one pixel");
    }
    // Even interval-skipped input advances the stale-sequence gate.
    p.configure(configuration());
    p.process(*frame(1,0)); p.process(*frame(10,50));
    check(p.process(*frame(9,100)).empty(), "Skipped sequence remains stale");
    p.process(*frame(11,200));
    check(p.process(*frame(12,300)).size() == 1, "Stale sequence cannot become an observation");
}
void byte_capacity() {
    RegionPipeline p; p.configure(configuration(4000,2250));
    p.process(*frame(1,0,0,4000,2250)); p.process(*frame(2,100,0,4000,2250));
    auto held = p.process(*frame(3,300,0,4000,2250));
    check(held.size() == 1, "Large retained output");
    p.configure(configuration(1000,1500));
    p.process(*frame(1,0,0,1000,1500)); p.process(*frame(2,100,0,1000,1500));
    check(p.process(*frame(3,300,0,1000,1500)).empty(), "Aggregate retained byte cap across configuration");
    held.clear();
    check(p.process(*frame(4,400,0,1000,1500)).size() == 1, "Byte cap retries after release");
}
void capacity() {
    RegionPipeline p; p.configure(configuration(10,10,3));
    p.process(*frame(1,0)); p.process(*frame(2,100));
    auto held = p.process(*frame(3,300));
    check(held.size() == 3, "Three region batch");
    p.reset(); p.configure(configuration(10,10,2));
    p.process(*frame(1,0,32)); p.process(*frame(2,100,32));
    check(p.process(*frame(3,300,32)).empty(), "Reset preserves output tracking");
    held.pop_back();
    check(p.process(*frame(4,400,32)).empty(), "Batch admission atomic");
    held.clear();
    check(p.process(*frame(5,500,32)).size() == 2, "Retry after release");
    ChangeSettings invalid; invalid.channel_delta = 0;
    rejects([&] { RegionPipeline rejected(invalid); });
    invalid = {}; invalid.changed_fraction = std::numeric_limits<double>::quiet_NaN();
    rejects([&] { RegionPipeline rejected(invalid); });
}
}
int main() {
    try { geometry(); detector(); thresholds_and_independence(); integer_threshold(); capacity(); byte_capacity(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    std::cout << "Region pipeline tests passed\n";
}
