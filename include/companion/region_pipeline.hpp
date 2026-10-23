#pragma once
#include "companion/frame.hpp"
#include "companion/regions.hpp"
#include <memory>

namespace companion {
struct RegionConfiguration {
    std::uint64_t session_id;
    std::size_t frame_width, frame_height;
    NormalizedRegion content;
    std::vector<NormalizedRegion> regions;
};
struct ChangeSettings {
    std::chrono::milliseconds sample_interval{100};
    std::chrono::milliseconds stable_duration{250};
    std::chrono::milliseconds max_observation_gap{500};
    std::size_t minimum_observations = 3;
    unsigned channel_delta = 16;
    double changed_fraction = 0.001;
};
struct RegionUpdate {
    std::size_t region_index;
    std::uint64_t generation;
    PixelRegion source_bounds;
    FramePtr crop;
};
FramePtr crop_frame(const Frame& frame, PixelRegion bounds);
// All operations belong to one owner thread. Returned crops own their storage.
class RegionPipeline {
public:
    explicit RegionPipeline(ChangeSettings settings = {});
    ~RegionPipeline();
    RegionPipeline(const RegionPipeline&) = delete;
    RegionPipeline& operator=(const RegionPipeline&) = delete;
    RegionPipeline(RegionPipeline&&) = delete;
    RegionPipeline& operator=(RegionPipeline&&) = delete;
    void configure(const RegionConfiguration& configuration);
    void reset() noexcept;
    bool configured() const noexcept;
    std::uint64_t generation() const noexcept;
    std::vector<RegionUpdate> process(const Frame& frame);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
