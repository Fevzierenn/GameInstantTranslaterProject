#include "companion/mock_frame_source.hpp"
#include <iostream>
int main() {
    companion::MockFrameSource source;
    source.start();
    source.pump();
    source.pump();
    auto frame = source.take_latest();
    if (!frame || frame->metadata().sequence_id != 2 || source.replacements() != 1) { return 1; }
    std::cout << "Mock session=" << frame->metadata().session_id << " sequence=" << frame->metadata().sequence_id
              << " size=2x2 stride=" << frame->metadata().stride << " replacements=" << source.replacements() << '\n';
    source.inject_error("simulated disconnect");
    std::cout << "Mock error: " << source.last_error() << '\n';
    source.start();
    source.pump();
    auto restarted = source.take_latest();
    if (!restarted || restarted->metadata().session_id == frame->metadata().session_id) { return 1; }
    source.stop();
    std::cout << "Mock restarted session=" << restarted->metadata().session_id << "; stopped cleanly\n";
}
