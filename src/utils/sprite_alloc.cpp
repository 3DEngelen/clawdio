#include "sprite_alloc.h"
#include "debug.h"
#include "../config/config.h"

#include <stdlib.h>
#include <string.h>
#include <esp_heap_caps.h>

// PSRAM-capable targets only; the C3 has none and uses plain malloc.
#if defined(BOARD_HAS_PSRAM) && BOARD_HAS_PSRAM
#define SPRITE_ALLOC_HAS_PSRAM 1
#else
#define SPRITE_ALLOC_HAS_PSRAM 0
#endif

size_t SpriteAlloc::frame_bytes() {
    return (size_t)SPRITE_WIDTH * SPRITE_HEIGHT * sizeof(uint16_t);
}

static uint16_t *_finish(void *p, const char *what) {
    if (!p) {
        LOG_DISP("Sprite alloc failed: %s (%u bytes)", what, (unsigned)SpriteAlloc::frame_bytes());
        return nullptr;
    }
    memset(p, 0, SpriteAlloc::frame_bytes());
    return (uint16_t *)p;
}

uint16_t *SpriteAlloc::alloc_display_buffer() {
#if SPRITE_ALLOC_HAS_PSRAM
    return _finish(heap_caps_malloc(frame_bytes(), MALLOC_CAP_DMA | MALLOC_CAP_8BIT), "display");
#else
    return _finish(malloc(frame_bytes()), "display");
#endif
}

uint16_t *SpriteAlloc::alloc_decode_buffer() {
#if SPRITE_ALLOC_HAS_PSRAM
    void *p = heap_caps_malloc(frame_bytes(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = malloc(frame_bytes());
    return _finish(p, "decode");
#else
    return _finish(malloc(frame_bytes()), "decode");
#endif
}

uint16_t *SpriteAlloc::alloc_back_buffer_psram() {
#if SPRITE_ALLOC_HAS_PSRAM
    return _finish(heap_caps_malloc(frame_bytes(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT), "back (psram)");
#else
    return alloc_display_buffer();
#endif
}
