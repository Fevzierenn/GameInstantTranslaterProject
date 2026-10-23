#include "companion/mock_frame_source.hpp"
#include "companion/regions.hpp"
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>
static_assert(!std::is_copy_constructible_v<companion::MockFrameSource>);
static_assert(!std::is_copy_assignable_v<companion::MockFrameSource>);
static_assert(!std::is_move_constructible_v<companion::MockFrameSource>);
static_assert(!std::is_move_assignable_v<companion::MockFrameSource>);
namespace {
void check(bool value, const char* message) { if (!value) { throw std::runtime_error(message); } }
template<class F> void rejects(F action) {
    try { action(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Invalid input accepted");
}
void frames() {
    std::array<std::byte, 24> data{};
    data[12] = std::byte{42};
    companion::FrameMetadata m{1, 1, std::chrono::steady_clock::now(), 2, 2, 12,
        companion::PixelFormat::bgra8, companion::ColorSpace::srgb_sdr, std::nullopt};
    auto f = companion::Frame::copy(m, data);
    data[12] = std::byte{0};
    check(f->pixels()[12] == std::byte{42} && f->metadata().stride == 12, "Ownership/padding");
    m.width = std::numeric_limits<std::size_t>::max();
    rejects([&] { companion::Frame::copy(m, data); });
    m.width = 2; m.height = std::numeric_limits<std::size_t>::max();
    rejects([&] { companion::Frame::copy(m, data); });
    m.height = 2; m.stride = 7;
    rejects([&] { companion::Frame::copy(m, data); });
    m.stride = 12;
    rejects([&] { companion::Frame::copy(m, std::span(data).first(23)); });
    m.width = 0;
    rejects([&] { companion::Frame::copy(m, data); });
    m.width = 2; m.source_timestamp = companion::SourceTimestamp{7, 1, 0};
    rejects([&] { companion::Frame::copy(m, data); });
    m.source_timestamp = companion::SourceTimestamp{-7, 1, 90000};
    check(companion::Frame::copy(m, data)->metadata().source_timestamp->pts == -7, "PTS");
}
void regions() {
    companion::Regions r;
    const std::array valid{companion::NormalizedRegion{0.25, 0.25, 0.5, 0.5}};
    r.set(valid);
    auto p = r.map(10, 10).at(0);
    check(p.x == 2 && p.y == 2 && p.width == 6 && p.height == 6, "Region rounding");
    p = r.map(20, 8).at(0);
    check(p.x == 5 && p.y == 2 && p.width == 10 && p.height == 4, "Resize remap");
    const std::array nan{companion::NormalizedRegion{std::numeric_limits<double>::quiet_NaN(), 0, 1, 1}};
    rejects([&] { r.set(nan); });
    const std::array inf{companion::NormalizedRegion{0, 0, std::numeric_limits<double>::infinity(), 1}};
    rejects([&] { r.set(inf); });
    const std::array outside{companion::NormalizedRegion{0.8, 0, 0.3, 1}};
    rejects([&] { r.set(outside); });
    const std::array zero{companion::NormalizedRegion{0, 0, 0, 1}};
    rejects([&] { r.set(zero); });
    const std::array<companion::NormalizedRegion, 4> many{};
    rejects([&] { r.set(many); });
    rejects([&] { r.map(0, 5); });
    check(r.generation() == 1 && r.map(10, 10).size() == 1, "Failed edits changed regions");
    const std::array full{companion::NormalizedRegion{0, 0, 1, 1}};
    r.set(full); p = r.map(7, 3).at(0);
    check(p.width == 7 && p.height == 3 && r.generation() == 2, "Full bounds");
    r.set({}); check(r.map(5, 5).empty() && r.generation() == 3, "Clear regions");
}
void lifecycle() {
    companion::FramePtr retained;
    std::uint64_t old = 0;
    {
        companion::MockFrameSource s;
        check(!s.pump() && !s.take_latest(), "Stopped produced");
        s.start(); old = s.session_id(); s.start();
        check(s.session_id() == old, "Duplicate start");
        check(s.pump() && s.pump(), "Pump"); retained = s.take_latest();
        check(retained->metadata().sequence_id == 2 && s.replacements() == 1 && !s.take_latest(), "Latest slot");
        s.pump(); auto second = s.take_latest();
        check(second->metadata().acquired_at >= retained->metadata().acquired_at, "Monotonic timestamp");
        s.pump(); auto third = s.take_latest();
        check(!s.pump() && s.capacity_drops() == 1, "Outstanding bound");
        second.reset(); check(s.pump(), "Capacity recovery");
        s.stop(); s.stop();
        check(s.state() == companion::SourceState::stopped && !s.take_latest() && !s.pump(), "Stop");
        s.start(); check(s.session_id() != old && s.pump(), "Restart");
        s.cancel(); check(s.state() == companion::SourceState::cancelled && !s.take_latest() && !s.pump(), "Cancel");
        const auto cancelled = s.session_id(); s.start();
        check(s.session_id() != cancelled, "Cancel session");
        s.pump(); s.inject_error("disconnect");
        check(s.state() == companion::SourceState::error && s.last_error() == "disconnect" && s.error_info().category == companion::SourceErrorCategory::native_failure && !s.take_latest() && !s.pump(), "Error");
        const auto failed = s.session_id(); s.start();
        check(s.session_id() != failed && s.last_error().empty(), "Error reconnect");
        third.reset(); check(s.pump(), "Reconnect pump");
        check(s.take_latest()->metadata().sequence_id == 1, "Reconnect sequence");
    }
    check(retained->metadata().session_id == old && retained->pixels()[0] == std::byte{2}, "Source destruction lifetime");
    companion::MockFrameSource other; other.start(); check(other.session_id() != old, "Global session identity");
}
}
int main() {
    try { frames(); regions(); lifecycle(); std::cout << "PASS: ownership/layout, regions, bounded lifecycle\n"; }
    catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
