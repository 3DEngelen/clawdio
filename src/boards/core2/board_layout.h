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
#define FOCUS_SPRITE_Y       ((SCREEN_HEIGHT - SPRITE_HEIGHT) / 2 - 8)   // 24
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

// WiFi icon (top-left corner is fully visible on a rectangular panel)
#define WIFI_ICON_X          8
#define WIFI_ICON_Y          4
#define WIFI_ICON_SIZE       12

// Clear-rect sizes for the text layers (must stay clear of the mascot and arcs)
#define PCT_CLEAR_H          (USED_TEXT_Y + 8 - USAGE_TEXT_Y)   // 50
#define TIMER_CLEAR_W        120   // x = 188..307, right of the mascot (ends x=183)
