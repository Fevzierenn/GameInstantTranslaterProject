#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct WgcBridge WgcBridge;
typedef struct WgcView {
    const unsigned char* pixels;
    size_t width, height, stride;
    int64_t source_time;
    uint64_t received, replaced, resized;
    double acquisition_us, gpu_us;
} WgcView;
enum WgcFailure { WGC_NATIVE = 1, WGC_INVALID_TARGET, WGC_CLOSED, WGC_BOUNDS, WGC_DEVICE_LOST };
int32_t wgc_open(uintptr_t window, uint32_t expected_pid, size_t max_width, size_t max_height, size_t max_bytes, WgcBridge** result, int* failure);
// Returns S_OK, S_FALSE (empty/discarded), or failing HRESULT. A mapped view lasts until release.
int32_t wgc_poll(WgcBridge* bridge, int readback, WgcView* view, int* failure);
void wgc_release_view(WgcBridge* bridge);
void wgc_close(WgcBridge* bridge);
#ifdef __cplusplus
}
#endif
