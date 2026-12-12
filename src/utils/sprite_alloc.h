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

    // Documented fallback (not implemented): if internal RAM is too tight on
    // a PSRAM board, the back buffer can move to PSRAM at the cost of a
    // memcpy into a DMA-capable buffer before each blit.

} // namespace SpriteAlloc
