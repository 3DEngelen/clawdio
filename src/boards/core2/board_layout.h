#pragma once

#include <stdint.h>

// =============================================================
// Core2 board layout — M5Stack Core2 v1.3, 320x240 ILI9342C
// "Hero + bottom bar": 176px mascot left, the session arc top-right showing
// what is LEFT of the 5h limit, and the weekly limit as a full-width bar along
// the bottom (also what is left). Message line under the bar.
// Starting values; ticket "Core2 layout tuned on device" refines them.
// =============================================================

// --- Identity (boot log banner) ---
#define BOARD_NAME "M5Stack Core2 v1.3 + ILI9342C 320x240"

// --- Display ---
#define SCREEN_WIDTH       320
#define SCREEN_HEIGHT      240

// --- Sprite ---
#define SPRITE_WIDTH       176
#define SPRITE_HEIGHT      176
#define SPRITE_FRAMES      8
#define SPRITE_BPP         2
#define SPRITE_FRAME_BYTES (SPRITE_WIDTH * SPRITE_HEIGHT * SPRITE_BPP)

#define SPRITE_X           8
#define SPRITE_Y           17      // ends y 192; the weekly row starts at 193

// --- Hero layout (usage shown as what is LEFT, weekly bar) ---
// The C3 keeps the stock layout: its board_layout.h sets this to 0.
#define HAS_HERO_LAYOUT      1

// The Daemon can push Status payloads over the USB serial port (api/serial_task.h). The C3 does
// not define this: its build is unchanged.
#define HAS_USB_SERIAL       1

// Which layout module draws this Board (display/hero_layout.h); see c3/board_layout.h.
#define BOARD_LAYOUT         HeroLayout


// Session (5h) arc, top-right. Centre y is per case (HERO_*_ARC_CY below).
#define GAUGE_SESSION_CENTER_X       250
#define GAUGE_SESSION_RADIUS_OUTER   60
#define GAUGE_SESSION_RADIUS_INNER   48
#define GAUGE_SESSION_START_DEG      225.0f
#define GAUGE_SESSION_SWEEP_DEG      270.0f

// Text inside and under the arc, centred on GAUGE_SESSION_CENTER_X.
// The big "NN% left" number shrinks from scale 4 until it fits HERO_PCT_MAX_W
// (the arc's inner chord at the number's top is about 89 px). The clear rect is
// the same width and stays inside the ring.
#define HERO_PCT_MAX_W       84
#define HERO_PCT_CLEAR_W     84
#define HERO_PCT_CLEAR_H     56
#define HERO_TIMER_CLEAR_X   190   // right of the mascot (ends x 183)
#define HERO_TIMER_CLEAR_W   120

// Weekly bar: text row above the bar, bar filled with what is left.
#define HERO_BAR_X           8
#define HERO_BAR_W           304
#define HERO_BAR_H           12

// Message line: centred, scale 2 if it fits HERO_MSG_MAX_W, else scale 1.
#define HERO_MSG_CENTER_X    160
#define HERO_MSG_MAX_W       312

// --- One account (no header strip): the full 240 px, nothing shifts ---
#define HERO_ARC_CY          72
#define HERO_PCT_Y           54    // "NN%" (arc centre - 18)
#define HERO_LEFT_Y          86    // "left" under it, scale 2
#define HERO_LABEL_Y         122   // "SESSION 5H", scale 2
#define HERO_RESET_Y         140   // session reset timer, scale 2
#define HERO_TIMER_CLEAR_Y   122   // label + timer rows
#define HERO_TIMER_CLEAR_H   34
#define HERO_WEEK_LABEL_X    8     // "WEEK NN% left", scale 2, left aligned
#define HERO_WEEK_LABEL_Y    194
#define HERO_WEEK_LABEL_SCALE 2
#define HERO_WEEK_RESET_X    312   // weekly reset, scale 2, right aligned, same row
#define HERO_WEEK_RESET_Y    194
#define HERO_WEEK_RESET_RIGHT 1
#define HERO_BAR_Y           210   // ends y 221
#define HERO_WEEK_CLEAR_X    0
#define HERO_WEEK_CLEAR_Y    193
#define HERO_WEEK_CLEAR_W    320
#define HERO_WEEK_CLEAR_H    29
#define HERO_MSG_Y           225   // scale 2 is 14 px: ends y 238
#define HERO_MSG_CLEAR_Y     222
#define HERO_MSG_CLEAR_H     18
#define HERO_DIVIDER_Y       0     // none

// Focus mode (mascot centered, text larger)
#define FOCUS_SPRITE_X       ((SCREEN_WIDTH - SPRITE_WIDTH) / 2)          // 72
#define FOCUS_SPRITE_Y       ((SCREEN_HEIGHT - SPRITE_HEIGHT) / 2 - 8)   // 24
#define FOCUS_TEXT_CENTER_X  (SCREEN_WIDTH / 2)                           // 160
#define FOCUS_NOTIF_Y        208
#define FOCUS_WIFI_X         160
#define FOCUS_WIFI_Y         6

// Touch (FT6336). Swipe or a tap on the header strip swaps the displayed account.
#define HAS_TOUCH            1
#define HEADER_STRIP_H       40    // full-width tap target at the top of the screen
#define TOUCH_SWIPE_MIN_PX   40    // horizontal travel that counts as a swipe
#define TOUCH_TAP_MAX_PX     12    // finger drift a tap may have

// Header strip, drawn only with 2+ accounts (see header_strip.h). With one
// account there is no strip and nothing moves.
//
// With the strip only 200 px are left (y 40..239), and the 176 px mascot (sprites
// exist at 176 only) takes y 40..215. So the one-account bottom bar cannot be
// used: the weekly limit moves into the right column under the session arc as a
// compact block (label row, thin bar, reset row), the arc moves down so its top
// ring stays below the strip, and the message line sits under a divider in the
// 24 px below the mascot, at scale 2 only if it fits. Mascot y = SPRITE_Y +
// HEADER_CONTENT_DY = 40.
// TODO(device): every HERO_STRIP_* value is computed, not seen on the panel:
// check the arc top (y 40), the stacked texts and the 24 px message band.
#define HAS_HEADER_STRIP     1
#define HEADER_CONTENT_DY    23

#define HERO_STRIP_ARC_CY          100   // ring top y 40, open end about y 142
#define HERO_STRIP_PCT_Y           82
#define HERO_STRIP_LEFT_Y          114
#define HERO_STRIP_LABEL_Y         144
#define HERO_STRIP_RESET_Y         160
#define HERO_STRIP_TIMER_CLEAR_Y   144
#define HERO_STRIP_TIMER_CLEAR_H   32
// Weekly limit: full width along the bottom, in the 24 px under the mascot
// (y 216..239): label row at scale 2 (14 px), then the bar. No divider.
#define HERO_STRIP_WEEK_LABEL_X    8
#define HERO_STRIP_WEEK_LABEL_Y    216
#define HERO_STRIP_WEEK_LABEL_SCALE 2
#define HERO_STRIP_WEEK_RESET_X    312   // same row, right aligned
#define HERO_STRIP_WEEK_RESET_Y    216
#define HERO_STRIP_WEEK_RESET_RIGHT 1
#define HERO_STRIP_BAR_X           8
#define HERO_STRIP_BAR_Y           231
#define HERO_STRIP_BAR_W           304
#define HERO_STRIP_BAR_H           8     // ends y 238
#define HERO_STRIP_WEEK_CLEAR_X    0
#define HERO_STRIP_WEEK_CLEAR_Y    216
#define HERO_STRIP_WEEK_CLEAR_W    320
#define HERO_STRIP_WEEK_CLEAR_H    24
// Message line: wrapped (scale 2 up to 2 lines, else scale 1 up to 3) in the right column under the
// session arc, where the weekly block used to be.
#define HERO_STRIP_MSG_X           252   // column centre
#define HERO_STRIP_MSG_W           124   // wrap width
#define HERO_STRIP_MSG_Y           180   // top of the first line
#define HERO_STRIP_MSG_CLEAR_X     188
#define HERO_STRIP_MSG_CLEAR_W     132
#define HERO_STRIP_MSG_CLEAR_Y     178
#define HERO_STRIP_MSG_CLEAR_H     36
#define HERO_STRIP_DIVIDER_Y       0     // none

// --- The hero layout's vertical/weekly/message geometry as one struct ---
// display/hero_layout.cpp reads these two instead of the ~30 HERO_* and HERO_STRIP_* macros
// above (which stay the place the numbers are tuned). One account uses HERO_ONE, two or more
// (the header strip shows) use HERO_STRIP.
struct hero_layout_t {
    int16_t arc_cy, pct_y, left_y, label_y, reset_y, timer_clear_y, timer_clear_h;
    int16_t week_label_x, week_label_y, week_reset_x, week_reset_y;
    uint8_t week_label_scale;
    bool    week_reset_right;
    int16_t bar_x, bar_y, bar_w, bar_h;
    int16_t week_clear_x, week_clear_y, week_clear_w, week_clear_h;
    int16_t msg_y, msg_clear_y, msg_clear_h, divider_y;
    int16_t msg_x, msg_clear_x, msg_clear_w;
    int16_t msg_wrap_w;   // 0 = one centred line, else word-wrap to this width
    int16_t focus_clear_half_w, focus_clear_h;   // Focus mode text clear rect: FOCUS_TEXT_CENTER_X +- half_w
};

// One account: the message line is one centred line across the full width (nothing to wrap).
#define HERO_MSG_CLEAR_X     0
#define HERO_MSG_WRAP_W      0     // 0 = no wrap
// Focus mode status line: clear rect around FOCUS_TEXT_CENTER_X, at FOCUS_NOTIF_Y.
#define HERO_FOCUS_CLEAR_HALF_W 100
#define HERO_FOCUS_CLEAR_H   20

// C++11 has no designated initialisers, so every value carries its field name in a comment
// and the macro that supplies a "none" (0) is named: reordering the struct then shows up as a
// comment that no longer matches its field.
static const hero_layout_t HERO_ONE = {
    HERO_ARC_CY, HERO_PCT_Y, HERO_LEFT_Y, HERO_LABEL_Y, HERO_RESET_Y,          // arc_cy, pct_y, left_y, label_y, reset_y
    HERO_TIMER_CLEAR_Y, HERO_TIMER_CLEAR_H,                                    // timer_clear_y, timer_clear_h
    HERO_WEEK_LABEL_X, HERO_WEEK_LABEL_Y, HERO_WEEK_RESET_X, HERO_WEEK_RESET_Y, // week_label_x/y, week_reset_x/y
    HERO_WEEK_LABEL_SCALE, HERO_WEEK_RESET_RIGHT != 0,                         // week_label_scale, week_reset_right
    HERO_BAR_X, HERO_BAR_Y, HERO_BAR_W, HERO_BAR_H,                            // bar_x, bar_y, bar_w, bar_h
    HERO_WEEK_CLEAR_X, HERO_WEEK_CLEAR_Y, HERO_WEEK_CLEAR_W, HERO_WEEK_CLEAR_H, // week_clear_x/y/w/h
    HERO_MSG_Y, HERO_MSG_CLEAR_Y, HERO_MSG_CLEAR_H, HERO_DIVIDER_Y,            // msg_y, msg_clear_y, msg_clear_h, divider_y
    HERO_MSG_CENTER_X, HERO_MSG_CLEAR_X, SCREEN_WIDTH,                         // msg_x, msg_clear_x, msg_clear_w
    HERO_MSG_WRAP_W,                                                           // msg_wrap_w
    HERO_FOCUS_CLEAR_HALF_W, HERO_FOCUS_CLEAR_H,                               // focus_clear_half_w, focus_clear_h
};

static const hero_layout_t HERO_STRIP = {
    HERO_STRIP_ARC_CY, HERO_STRIP_PCT_Y, HERO_STRIP_LEFT_Y, HERO_STRIP_LABEL_Y, HERO_STRIP_RESET_Y, // arc_cy .. reset_y
    HERO_STRIP_TIMER_CLEAR_Y, HERO_STRIP_TIMER_CLEAR_H,                        // timer_clear_y, timer_clear_h
    HERO_STRIP_WEEK_LABEL_X, HERO_STRIP_WEEK_LABEL_Y, HERO_STRIP_WEEK_RESET_X, HERO_STRIP_WEEK_RESET_Y, // week_label_x/y, week_reset_x/y
    HERO_STRIP_WEEK_LABEL_SCALE, HERO_STRIP_WEEK_RESET_RIGHT != 0,             // week_label_scale, week_reset_right
    HERO_STRIP_BAR_X, HERO_STRIP_BAR_Y, HERO_STRIP_BAR_W, HERO_STRIP_BAR_H,    // bar_x, bar_y, bar_w, bar_h
    HERO_STRIP_WEEK_CLEAR_X, HERO_STRIP_WEEK_CLEAR_Y, HERO_STRIP_WEEK_CLEAR_W, HERO_STRIP_WEEK_CLEAR_H, // week_clear_x/y/w/h
    HERO_STRIP_MSG_Y, HERO_STRIP_MSG_CLEAR_Y, HERO_STRIP_MSG_CLEAR_H, HERO_STRIP_DIVIDER_Y, // msg_y, msg_clear_y, msg_clear_h, divider_y
    HERO_STRIP_MSG_X, HERO_STRIP_MSG_CLEAR_X, HERO_STRIP_MSG_CLEAR_W,          // msg_x, msg_clear_x, msg_clear_w
    HERO_STRIP_MSG_W,                                                          // msg_wrap_w
    HERO_FOCUS_CLEAR_HALF_W, HERO_FOCUS_CLEAR_H,                               // focus_clear_half_w, focus_clear_h
};

#define HEADER_CLEAR_X       24    // strip redraw leaves the WiFi icon (x 8..19) alone
#define HEADER_LABEL_X       76    // centre of the account label
#define HEADER_LABEL_Y       12
#define HEADER_LABEL_SCALE   2
#define HEADER_DOTS_X        200   // centre of the two page dots
#define HEADER_DOTS_Y        20
#define HEADER_DOT_GAP       22
#define HEADER_DOT_R         6
#define HEADER_ALERT_X       292   // other-account pulse dot
#define HEADER_ALERT_Y       20
#define HEADER_ALERT_R       4

// WiFi icon (top-left corner is fully visible on a rectangular panel)
#define WIFI_ICON_X          8
#define WIFI_ICON_Y          4
#define WIFI_ICON_SIZE       12
