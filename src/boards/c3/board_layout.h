#pragma once

#include <stdint.h>

// =============================================================
// C3 board layout — ESP32-C3 + GC9A01 240x240 round display
// =============================================================

// --- Identity (boot log banner) ---
#define BOARD_NAME "ESP32-C3 Super Mini + GC9A01 240x240"

// --- Display ---
#define SCREEN_WIDTH       240
#define SCREEN_HEIGHT      240
#define SCREEN_RADIUS      120   // Round display

// GC9A01 Memory Access Control (command 0x36) — controls mirror/rotate + BGR/RGB.
// If the mascot/text appear mirrored or rotated on your physical panel, this is
// the only thing that fixes it (panel COG orientation varies by manufacturing batch;
// wiring/pin numbers are not the cause). Try other values, reflash, and see which
// one produces upright, non-mirrored output:
//   0x08 (current)      no mirror/rotate, BGR order
//   0x48                mirror X
//   0x88                mirror Y
//   0xC8                mirror X+Y (180° rotate)
//   0x28 / 0x68 / 0xA8 / 0xE8   row/column exchange (90°/270° rotate variants)
// If colors look wrong (e.g. red/blue swapped) even after the mascot color fix,
// try clearing the BGR bit instead: 0x00, 0x40, 0x80, 0xC0, ...
#define DISPLAY_MADCTL     0x48

// --- Sprite ---
#define SPRITE_WIDTH       128
#define SPRITE_HEIGHT      128
#define SPRITE_FRAMES      8     // Frames per animation
#define SPRITE_BPP         2     // Bytes per pixel (RGB565)
#define SPRITE_FRAME_BYTES (SPRITE_WIDTH * SPRITE_HEIGHT * SPRITE_BPP)  // 32768

// Sprite position (centered horizontally, center vertically)
#define SPRITE_X           ((SCREEN_WIDTH  - SPRITE_WIDTH)  / 2)   // 56
#define SPRITE_Y           75

// --- UI Layout ---
// Horizontal center of the centered text column (percentage, timer, messages)
#define TEXT_CENTER_X        120

// Session (5h) gauge arc
#define GAUGE_SESSION_CENTER_X       120
#define GAUGE_SESSION_CENTER_Y       120
#define GAUGE_SESSION_RADIUS_OUTER   116
#define GAUGE_SESSION_RADIUS_INNER   108
#define GAUGE_SESSION_START_DEG      225.0f   // Start angle (degrees)
#define GAUGE_SESSION_SWEEP_DEG      270.0f   // End angle is start + sweep (495)

// Hero layout (remaining-usage view with a weekly bar, Core2). The C3 has no room: the weekly value is a
// text badge instead. A board with the hero layout sets HAS_HERO_LAYOUT to 1 and
// defines the HERO_* block (see core2/board_layout.h).
#define HAS_HERO_LAYOUT      0

// Which layout module draws this Board (display/round_layout.h); the compositor reads
// it as `namespace Layout = BOARD_LAYOUT;` and has no per-Board branch of its own.
#define BOARD_LAYOUT         RoundLayout


// No touch and no second account on the C3: no header strip.
#define HAS_HEADER_STRIP     0

// Focus mode (mascot centered, text larger)
#define FOCUS_SPRITE_X       SPRITE_X         // already centred on the round panel
#define FOCUS_TEXT_CENTER_X  TEXT_CENTER_X
#define FOCUS_SPRITE_Y       56    // (SCREEN_HEIGHT - SPRITE_HEIGHT) / 2
#define FOCUS_NOTIF_Y        188   // Below the focus-mode mascot (56 + 128 = 184)
#define FOCUS_WIFI_X         114
#define FOCUS_WIFI_Y         30

// Top texts
// 7D weekly badge sits above USAGE_TEXT_Y: at y=14 the visible circle still
// gives ~43px half-width (r=120, dy=~106..112), way more than the ~20px
// half-width "7D 100%" needs at scale 1, and it stays above (outside) the
// clear_region _render_percentage() uses (which starts at USAGE_TEXT_Y=25).
#define WEEKLY_BADGE_X       120
#define WEEKLY_BADGE_Y        14
#define USAGE_TEXT_Y         25
#define PCT_TEXT_Y           40
// PCT_TEXT_Y draws at scale 4 (28px tall), ending at row 67 — mascot starts
// at SPRITE_Y=75, leaving only 7px (exactly one text row) before it. 68 is
// the highest value that touches neither the percentage digits above nor
// the mascot below.
#define USED_TEXT_Y          68

// Bottom texts
// Mascot bottom edge is SPRITE_Y+SPRITE_HEIGHT-1 = 202. Timer/notification
// must start below that with a few px of margin so the mascot's frequent
// per-animation-frame redraw never erases them.
#define TIMER_TEXT_Y         206
#define NOTIF_TEXT_Y         216

// WiFi icon
#define WIFI_ICON_X          20
#define WIFI_ICON_Y          16
#define WIFI_ICON_SIZE       12


// Clear-rect sizes for the text layers (must stay clear of the mascot)
#define PCT_CLEAR_H          (SPRITE_Y - USAGE_TEXT_Y)   // 50
#define TIMER_CLEAR_W        140

// Sizes of the clear rects and text scales the round layout used to hold inline. Tuned here
// like the positions above; display/round_layout.cpp reads them through round_layout_t.
#define PCT_CLEAR_HALF_W         60    // percentage/"5H USAGE" clear rect: TEXT_CENTER_X +- 60
#define PCT_SCALE                4
#define TIMER_CLEAR_H            10
#define WEEKLY_CLEAR_HALF_W      45    // "7D 100%" badge clear rect
#define WEEKLY_CLEAR_H           9
#define NOTIF_CLEAR_HALF_W       100
#define NOTIF_CLEAR_H            30
#define FOCUS_NOTIF_CLEAR_H      20    // focus text is scale 2, one line
#define FOCUS_NOTIF_SCALE        2

// display/round_layout.cpp reads this one struct instead of the macros above (which stay the
// place the numbers are tuned), the same way hero_layout.cpp reads hero_layout_t on the Core2.
struct round_layout_t {
    int16_t text_cx;                               // centred text column
    int16_t arc_cx, arc_cy, arc_r_outer, arc_r_inner;
    float   arc_start_deg, arc_sweep_deg;
    int16_t usage_y, pct_y, used_y;                // "5H USAGE", number, "Used"
    int16_t pct_clear_half_w, pct_clear_h;
    uint8_t pct_scale;
    int16_t timer_y, timer_clear_w, timer_clear_h;
    int16_t weekly_x, weekly_y, weekly_clear_half_w, weekly_clear_h;
    int16_t notif_y, notif_clear_half_w, notif_clear_h;
    int16_t focus_cx, focus_notif_y, focus_notif_clear_h;
    uint8_t focus_notif_scale;
};

// Field names in comments: C++11 has no designated initialisers, so a reordered struct
// shows up as a comment that no longer matches its field.
static const round_layout_t ROUND_LAYOUT = {
    TEXT_CENTER_X,                                                             // text_cx
    GAUGE_SESSION_CENTER_X, GAUGE_SESSION_CENTER_Y,                            // arc_cx, arc_cy
    GAUGE_SESSION_RADIUS_OUTER, GAUGE_SESSION_RADIUS_INNER,                    // arc_r_outer, arc_r_inner
    GAUGE_SESSION_START_DEG, GAUGE_SESSION_SWEEP_DEG,                          // arc_start_deg, arc_sweep_deg
    USAGE_TEXT_Y, PCT_TEXT_Y, USED_TEXT_Y,                                     // usage_y, pct_y, used_y
    PCT_CLEAR_HALF_W, PCT_CLEAR_H,                                             // pct_clear_half_w, pct_clear_h
    PCT_SCALE,                                                                 // pct_scale
    TIMER_TEXT_Y, TIMER_CLEAR_W, TIMER_CLEAR_H,                                // timer_y, timer_clear_w, timer_clear_h
    WEEKLY_BADGE_X, WEEKLY_BADGE_Y, WEEKLY_CLEAR_HALF_W, WEEKLY_CLEAR_H,       // weekly_x, weekly_y, weekly_clear_half_w, weekly_clear_h
    NOTIF_TEXT_Y, NOTIF_CLEAR_HALF_W, NOTIF_CLEAR_H,                           // notif_y, notif_clear_half_w, notif_clear_h
    FOCUS_TEXT_CENTER_X, FOCUS_NOTIF_Y, FOCUS_NOTIF_CLEAR_H,                   // focus_cx, focus_notif_y, focus_notif_clear_h
    FOCUS_NOTIF_SCALE,                                                         // focus_notif_scale
};
