#pragma once

#include <stdint.h>
#include <stddef.h>

// =============================================================
// Sprite buffer allocation — one helper for every sprite-sized buffer.
// Buffer size comes from SPRITE_WIDTH/SPRITE_HEIGHT in board_layout.h.
// =============================================================

namespace SpriteAlloc {

    // Bytes in one sprite frame (RGB565).
    size_t frame_bytes();

    // Display (front/back) buffer: internal DMA-capable RAM, zero-filled.
    // Plain malloc on the C3 (no PSRAM, internal RAM is already DMA-capable).
    // Returns nullptr on failure.
    uint16_t *alloc_display_buffer();

    // RLE decode buffer: PSRAM where present, else internal RAM, zero-filled.
    // Returns nullptr on failure.
    uint16_t *alloc_decode_buffer();

    // Fallback if internal RAM is too tight on a PSRAM board: call this for
    // the back buffer instead of alloc_display_buffer(). It is not DMA-capable,
    // so the caller must memcpy into the DMA-capable front buffer before
    // each blit (extra copy per frame).
    uint16_t *alloc_back_buffer_psram();

} // namespace SpriteAlloc
