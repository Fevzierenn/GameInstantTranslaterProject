#include "vlc_bridge.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>

typedef struct libvlc_instance_t Instance;
typedef struct libvlc_media_t Media;
typedef struct libvlc_media_player_t Player;
struct VideoDecoder {
    HMODULE dll;
    Instance* instance;
    Media* media;
    Player* player;
    unsigned char* pixels;
    size_t width, height, stride;
    VideoFrameCallback callback;
    void* context;
    Instance* (*create_instance)(int, const char* const*);
    Media* (*create_media)(Instance*, const char*);
    void (*media_option)(Media*, const char*);
    Player* (*create_player)(Media*);
    void (*set_callbacks)(Player*, void* (*)(void*, void**),
        void (*)(void*, void*, void* const*), void (*)(void*, void*), void*);
    void (*set_format)(Player*, const char*, unsigned, unsigned, unsigned);
    int (*play)(Player*);
    void (*set_paused)(Player*, int);
    int (*state)(Player*);
    int64_t (*time)(Player*);
    void (*stop)(Player*);
    void (*release_player)(Player*);
    void (*release_media)(Media*);
    void (*release_instance)(Instance*);
    const char* (*version)(void);
};
static void* lock_pixels(void* context, void** planes) {
    VideoDecoder* decoder = context;
    planes[0] = decoder->pixels;
    return decoder;
}
static void unlock_pixels(void* context, void* picture, void* const* planes) {
    (void)context; (void)picture; (void)planes;
}
static void display_pixels(void* context, void* picture) {
    VideoDecoder* decoder = context;
    (void)picture;
    decoder->callback(decoder->context, decoder->pixels,
        decoder->width, decoder->height, decoder->stride);
}
void video_decoder_destroy(VideoDecoder* decoder) {
    if (!decoder) { return; }
    if (decoder->player) {
        decoder->stop(decoder->player);
        decoder->release_player(decoder->player);
    }
    if (decoder->media) { decoder->release_media(decoder->media); }
    if (decoder->instance) { decoder->release_instance(decoder->instance); }
    _aligned_free(decoder->pixels);
    if (decoder->dll) { FreeLibrary(decoder->dll); }
    free(decoder);
}
VideoDecoder* video_decoder_create(const wchar_t* dll_path, const char* media_path,
    unsigned width, unsigned height, double start_seconds, double seconds,
    VideoFrameCallback callback, void* context) {
    VideoDecoder* decoder = calloc(1, sizeof(*decoder));
    char option[96];
    const char* arguments[] = {"--intf=dummy", "--no-audio", "--no-video-title-show",
        "--no-osd", "--quiet", "--avcodec-hw=none"};
    if (!decoder || !callback || !dll_path || !media_path || !isfinite(start_seconds) ||
        start_seconds < 0 || start_seconds > 86400 || !isfinite(seconds) || seconds < 1 || seconds > 60 ||
        width == 0 || height == 0 ||
        width > 8192 || height > 8192 || (uint64_t)width * height * 4 > 64 * 1024 * 1024) {
        free(decoder); return NULL;
    }
    decoder->dll = LoadLibraryExW(dll_path, NULL,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!decoder->dll) { video_decoder_destroy(decoder); return NULL; }
    /* Function/data pointer sizes match on the supported Windows x64 ABI. Copy
     * export addresses to avoid ISO C function-pointer cast diagnostics. */
#define LOAD(field, symbol) do { FARPROC address = GetProcAddress(decoder->dll, symbol); \
    if (!address || sizeof(address) != sizeof(decoder->field)) { video_decoder_destroy(decoder); return NULL; } \
    memcpy(&decoder->field, &address, sizeof(address)); } while (0)
    LOAD(create_instance, "libvlc_new");
    LOAD(create_media, "libvlc_media_new_path");
    LOAD(media_option, "libvlc_media_add_option");
    LOAD(create_player, "libvlc_media_player_new_from_media");
    LOAD(set_callbacks, "libvlc_video_set_callbacks");
    LOAD(set_format, "libvlc_video_set_format");
    LOAD(play, "libvlc_media_player_play");
    LOAD(set_paused, "libvlc_media_player_set_pause");
    LOAD(state, "libvlc_media_player_get_state");
    LOAD(time, "libvlc_media_player_get_time");
    LOAD(stop, "libvlc_media_player_stop");
    LOAD(release_player, "libvlc_media_player_release");
    LOAD(release_media, "libvlc_media_release");
    LOAD(release_instance, "libvlc_release");
    LOAD(version, "libvlc_get_version");
#undef LOAD
    /* This diagnostic bridge pins the reviewed installed vmem implementation:
     * VLC 3.0.8's vout thread serializes Prepare(lock/unlock) then Display. Its
     * single picture allocation is therefore borrowed only during display.
     * Re-evaluate buffer ownership before accepting a different VLC version. */
    if (!decoder->version() || strncmp(decoder->version(), "3.0.8 ", 6) != 0) {
        video_decoder_destroy(decoder); return NULL;
    }
    decoder->instance = decoder->create_instance((int)(sizeof(arguments) / sizeof(arguments[0])), arguments);
    if (!decoder->instance) { video_decoder_destroy(decoder); return NULL; }
    decoder->media = decoder->create_media(decoder->instance, media_path);
    if (!decoder->media) { video_decoder_destroy(decoder); return NULL; }
    snprintf(option, sizeof(option), ":start-time=%.3f", start_seconds);
    decoder->media_option(decoder->media, option);
    snprintf(option, sizeof(option), ":stop-time=%.3f", start_seconds + seconds);
    decoder->media_option(decoder->media, option);
    decoder->player = decoder->create_player(decoder->media);
    if (!decoder->player) { video_decoder_destroy(decoder); return NULL; }
    decoder->width = width; decoder->height = height; decoder->stride = (size_t)width * 4;
    decoder->callback = callback; decoder->context = context;
    decoder->pixels = _aligned_malloc(decoder->stride * height, 32);
    if (!decoder->pixels) { video_decoder_destroy(decoder); return NULL; }
    decoder->set_callbacks(decoder->player, lock_pixels, unlock_pixels, display_pixels, decoder);
    decoder->set_format(decoder->player, "RV32", width, height, (unsigned)decoder->stride);
    return decoder;
}
int video_decoder_play(VideoDecoder* decoder) { return decoder->play(decoder->player); }
void video_decoder_set_paused(VideoDecoder* decoder, int paused) { decoder->set_paused(decoder->player, paused); }
int video_decoder_state(VideoDecoder* decoder) { return decoder->state(decoder->player); }
int64_t video_decoder_approximate_time_ms(VideoDecoder* decoder) { return decoder->time(decoder->player); }
