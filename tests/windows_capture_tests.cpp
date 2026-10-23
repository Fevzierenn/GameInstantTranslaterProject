#include "companion/windows/window_capture_source.hpp"
#include <type_traits>
#include <iostream>
static_assert(!std::is_copy_constructible_v<companion::windows::WindowCaptureSource>);
static_assert(!std::is_move_constructible_v<companion::windows::WindowCaptureSource>);
int main() {
    companion::windows::WindowCaptureSource source(0);
    source.start();
    if (source.state() != companion::SourceState::error || source.error_info().category != companion::SourceErrorCategory::invalid_target || source.take_latest()) { return 1; }
    const auto old = source.session_id(); source.start();
    if (source.session_id() == old) { return 1; }
    source.cancel();
    if (source.state() != companion::SourceState::cancelled || source.take_latest()) { return 1; }
    source.stop();
    if (source.state() != companion::SourceState::stopped) { return 1; }
    std::cout << "PASS: invalid native target, unique restart, cancel/stop\n";
}
