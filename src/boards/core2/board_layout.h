#pragma once

// =============================================================
// Core2 board layout — M5Stack Core2 v1.3, 320x240 ILI9342C
// Variant B ("Split"): 176px mascot left, session gauge top-right,
// reset timer under it, small weekly gauge below, message line at the bottom.
// Starting values; ticket "Core2 Split layout tuned on device" refines them.
// =============================================================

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
#define SPRITE_Y           20

// --- UI Layout ---
// Centre of the right-hand column (percentage, timer)
#define TEXT_CENTER_X        248

// Session (5h) gauge arc
#define GAUGE_SESSION_CENTER_X       248
#define GAUGE_SESSION_CENTER_Y       80
#define GAUGE_SESSION_RADIUS_OUTER   60
#define GAUGE_SESSION_RADIUS_INNER   52
#define GAUGE_SESSION_START_DEG      225.0f
#define GAUGE_SESSION_SWEEP_DEG      270.0f

// Weekly (7d) gauge arc
#define HAS_WEEKLY_ARC       1
#define GAUGE_WEEKLY_CENTER_X        248
#define GAUGE_WEEKLY_CENTER_Y        190
#define GAUGE_WEEKLY_RADIUS_OUTER    30
#define GAUGE_WEEKLY_RADIUS_INNER    24
#define GAUGE_WEEKLY_START_DEG       225.0f
#define GAUGE_WEEKLY_SWEEP_DEG       270.0f

// Focus mode (mascot centered, text larger)
#define FOCUS_SPRITE_X       ((SCREEN_WIDTH - SPRITE_WIDTH) / 2)          // 72
#define FOCUS_SPRITE_Y       ((SCREEN_HEIGHT - SPRITE_HEIGHT) / 2 - 8)   // 24
#define FOCUS_TEXT_CENTER_X  (SCREEN_WIDTH / 2)                           // 160
#define FOCUS_NOTIF_Y        208
#define FOCUS_WIFI_X         160
#define FOCUS_WIFI_Y         6

// Texts (right column)
#define WEEKLY_BADGE_X       248
#define WEEKLY_BADGE_Y       160
#define USAGE_TEXT_Y         58
#define PCT_TEXT_Y           70
#define USED_TEXT_Y          100
#define TIMER_TEXT_Y         146
#define NOTIF_TEXT_Y         222

// Touch (FT6336). Swipe or a tap on the header strip swaps the displayed account.
#define HAS_TOUCH            1
#define HEADER_STRIP_H       40    // full-width tap target at the top of the screen
#define TOUCH_SWIPE_MIN_PX   40    // horizontal travel that counts as a swipe
#define TOUCH_TAP_MAX_PX     12    // finger drift a tap may have

// Header strip, drawn only with 2+ accounts (see header_strip.h). With one
// account there is no strip and nothing below moves. With the strip, the
// mascot, gauges and right-column texts shift down by HEADER_CONTENT_DY so the
// 176 px mascot (y 40..215) still fits above the message line (y 222).
// The weekly arc centre moves to GAUGE_WEEKLY_CENTER_Y + HEADER_CONTENT_DY (210);
// radius 30 reaches y 240, but its open bottom gap leaves only the arc ends
// (about y 231) above the message line.
// TODO(device): confirm 176 px fits under the strip (else 160 px sprites),
// and that the weekly arc and divider look right.
#define HAS_HEADER_STRIP     1
#define HEADER_CONTENT_DY    20
// Message line under a full-width divider, just below the shifted weekly arc ends.
// TODO(device): tune; the divider may touch the arc ends.
#define HEADER_NOTIF_Y       (GAUGE_WEEKLY_CENTER_Y + HEADER_CONTENT_DY + (GAUGE_WEEKLY_RADIUS_OUTER * 7) / 10 + 1)  // 232
#define HEADER_DIVIDER_Y     (HEADER_NOTIF_Y - 2)   // 230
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

// Clear-rect sizes for the text layers (must stay clear of the mascot and arcs)
#define PCT_CLEAR_H          (USED_TEXT_Y + 8 - USAGE_TEXT_Y)   // 50
#define TIMER_CLEAR_W        120   // x = 188..307, right of the mascot (ends x=183)
