#pragma once

#include "companion/frame.hpp"
#include "vlc_bridge.h"
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

// The window thread owns the decoder and its controls. The VLC callback only
// publishes one copied frame under the mutex and never accesses the window.
class ReplaySource {
public:
    ReplaySource(std::filesystem::path library, std::filesystem::path media,
        unsigned start_seconds, unsigned seconds)
        : library_(library.make_preferred()), media_(media.make_preferred().u8string()),
          start_seconds_(start_seconds), seconds_(seconds) {
        start();
    }

    void start() {
        if (decoder_) {
            pause(false);
            return;
        }
        previous_={};
        paused_=false;
        decoder_.reset(video_decoder_create(library_.c_str(),reinterpret_cast<const char*>(media_.c_str()),
            1920,1080,start_seconds_,seconds_,deliver,this));
        if (!decoder_ || video_decoder_play(decoder_.get())!=0)
            throw std::runtime_error("Could not start the local VLC replay");
    }
    void hold_preview() {
        // End the preview decoder after copying its first picture. The real
        // playback starts at the requested offset even if VLC is still seeking.
        decoder_.reset();
        (void)take_latest();
    }

    companion::FramePtr take_latest() {
        const std::lock_guard lock(mutex_);
        return std::exchange(latest_,{});
    }
    void pause(bool paused) {
        paused_=paused;
        sync_transport();
    }
    void sync_transport() {
        // Seeking can deliver the first picture before VLC accepts a pause.
        // Reconcile the requested state until the player actually reaches it.
        if (!decoder_) return;
        const int state=video_decoder_state(decoder_.get());
        if ((paused_ && state==3) || (!paused_ && state==4))
            video_decoder_set_paused(decoder_.get(),paused_);
    }
    bool finished() const {
        if (!decoder_) return false;
        const int state=video_decoder_state(decoder_.get());
        return state==5 || state==6 || state==7;
    }

private:
    using Clock=std::chrono::steady_clock;
    static void deliver(void* context, const unsigned char* pixels, std::size_t width,
        std::size_t height, std::size_t stride) noexcept {
        auto& self=*static_cast<ReplaySource*>(context);
        try {
            const auto now=Clock::now();
            const std::lock_guard lock(self.mutex_);
            if (self.previous_!=Clock::time_point{} && now-self.previous_<std::chrono::milliseconds(60)) return;
            self.previous_=now;
            self.latest_=companion::Frame::copy({1,++self.sequence_,now,width,height,stride,
                companion::PixelFormat::bgra8,companion::ColorSpace::srgb_sdr,{}},
                {reinterpret_cast<const std::byte*>(pixels),stride*height});
        } catch (...) {
            // Never let an exception cross the C callback boundary.
        }
    }

    std::mutex mutex_;
    std::filesystem::path library_;
    std::u8string media_;
    unsigned start_seconds_, seconds_;
    companion::FramePtr latest_;
    Clock::time_point previous_{};
    std::uint64_t sequence_=0;
    bool paused_=false;
    // Destroy first, joining callbacks before their context members are freed.
    std::unique_ptr<VideoDecoder,decltype(&video_decoder_destroy)> decoder_{nullptr,video_decoder_destroy};
};
