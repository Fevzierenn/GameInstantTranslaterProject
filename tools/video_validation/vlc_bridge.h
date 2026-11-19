#pragma once
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/* Private C17 Windows/libVLC boundary. The callback borrows packed RV32 pixels
 * until it returns. Stop joins decoder callbacks before destroying storage.
 * All controls are owner-thread only; callback runs on a libVLC thread. */
typedef struct VideoDecoder VideoDecoder;
typedef void (*VideoFrameCallback)(void* context, const unsigned char* pixels,
    size_t width, size_t height, size_t stride);
#ifdef __cplusplus
extern "C" {
#endif
VideoDecoder* video_decoder_create(const wchar_t* dll_path, const char* media_path,
    unsigned width, unsigned height, double start_seconds, double seconds,
    VideoFrameCallback callback, void* context);
int video_decoder_play(VideoDecoder* decoder);
void video_decoder_set_paused(VideoDecoder* decoder, int paused);
int video_decoder_state(VideoDecoder* decoder);
int64_t video_decoder_approximate_time_ms(VideoDecoder* decoder);
void video_decoder_destroy(VideoDecoder* decoder);
#ifdef __cplusplus
}
#endif
