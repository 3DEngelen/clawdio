#pragma once

#include <stdint.h>

// =============================================================
// Application Configuration
// =============================================================

// Per-board display/sprite/UI geometry (found via the env include path)
#include "board_layout.h"

// --- Animation Timing ---
#define ANIM_TICK_MS       16    // ~60 Hz animation tick
#define ANIM_QUEUE_SIZE    8     // Max queued animations

// Auto-blink timing (randomized between min and max)
#define BLINK_MIN_MS       3000
#define BLINK_MAX_MS       7000

// Random idle event timing
#define IDLE_EVENT_MIN_MS  15000
#define IDLE_EVENT_MAX_MS  30000

// Auto-blink / idle-event timing while an active loop (THINKING/READING/
// WORKING/COMPILING) is the base animation — slower than true idle so the
// micro-animations don't distract from the primary loop.
#define ACTIVE_BLINK_MIN_MS       4000
#define ACTIVE_BLINK_MAX_MS       9000
#define ACTIVE_IDLE_EVENT_MIN_MS  20000
#define ACTIVE_IDLE_EVENT_MAX_MS  40000

// --- State Machine Timing ---
#define LOGIC_TICK_MS      500   // State evaluation interval
#define INBOX_POLL_MS       50   // Logic task drains the inbox this often between evaluations
#define IDLE_TIMEOUT_MS    300000  // 5 minutes → yawning → sleeping
// Just past one ANIM_YAWNING cycle (8*140=1120ms) plus room for the queued
// ANIM_SURPRISED (8*100=800ms) on the wake path — was 5000ms, which left the
// mascot sitting on its now-finished-and-fallen-back-to-sleeping-loop
// animation for ~4s while the state itself hadn't moved on yet.
#define YAWN_DURATION_MS   2200

// One-shot forced interjection during a long THINKING/COMPILING stay, so a
// slow response doesn't read as the mascot being frozen.
#define STATE_ESCALATION_MS 8000

// How many ERROR/RATE_LIMITED entries in a row (without a clean IDLE or
// ANSWER_FINISHED in between) before the mascot switches to ANIM_ANGRY
// instead of its normal ANIM_ERROR/ANIM_OVERLOADED loop.
#define ERROR_ANGER_THRESHOLD 3

// --- Token Thresholds (Usage Percentage) ---
#define TOKEN_CRITICAL_PCT  95    // >= 95% → ENDING / OVERLOADED
#define TOKEN_LOW_PCT       80    // >= 80% → SAD / ENDING
#define TOKEN_WARNING_PCT   50    // >= 50% → LOW_TOKENS
#define TOKEN_GOOD_PCT      20    // <= 20% → Normal
#define TOKEN_GREAT_PCT      5    // <= 5%  → COOL (random trigger)

// --- API Polling ---
#define API_POLL_NORMAL_MS   5000   // Normal polling interval
#define API_POLL_ACTIVE_MS   2000   // While Claude is active
// The Activity only updates when this poll fires, and waking up out
// of STATE_SLEEPING depends on seeing fresh activity — so this is directly
// how long a real wake-up can take to even be noticed. Use the ACTIVE tier,
// not NORMAL: this endpoint is the local daemon, not the rate-limited
// Anthropic API, so there's no cost to polling it fast even while asleep,
// and "wake up when I come back" is exactly the moment latency matters most.
#define API_POLL_SLEEP_MS    API_POLL_ACTIVE_MS
#define API_TIMEOUT_MS       3000   // HTTP request timeout
#define API_STALE_MS         30000  // If no fresh data for 30s → offline

// --- USB serial receiver (Core2; the C3 keeps it off) ---
#define SERIAL_POLL_MS       20     // how often the serial task drains the port
// USB mode (#89): no valid Status line for this long shows the offline message instead of stale
// data (the pure rule is state/link_freshness.h). The Daemon sends on every poll and re-sends at
// a 5 s heartbeat (daemon/serial_sender.py HEARTBEAT_S), so 15 s is three missed heartbeats: long
// enough that one dropped line never flickers the screen, short enough that an unplugged cable
// is noticed at once. Change it together with that heartbeat.
#define USB_OFFLINE_MS       15000

// --- WiFi ---
#define WIFI_RETRY_DELAY_MS  10000  // Retry WiFi connection every 10s
#define WIFI_MAX_RETRIES     0      // 0 = infinite retries

// How many consecutive failed connection attempts (with saved/fallback
// credentials that keep not working) before giving up and dropping back
// into the setup portal automatically, instead of retrying forever with
// no way for the user to fix it short of a manual reflash.
#define WIFI_SETUP_FALLBACK_RETRIES 3

// --- Display Backlight ---
#define BL_PWM_CHANNEL       0
#define BL_PWM_FREQ          5000   // 5 kHz PWM
#define BL_PWM_RESOLUTION    8      // 8-bit (0-255)
#define BL_BRIGHTNESS_FULL   255
#define BL_BRIGHTNESS_DIM    76     // ~30% for sleeping state
#define BL_BRIGHTNESS_OFF    0

// --- FreeRTOS Task Stack Sizes ---
#define STACK_WIFI_TASK      4096
#define STACK_API_TASK       8192
#define STACK_LOGIC_TASK     4096
#define STACK_ANIM_TASK      4096
#define STACK_DISPLAY_TASK   8192
#define STACK_SERIAL_TASK    6144   // USB serial receiver (Core2): JSON parse of a payload line

// --- FreeRTOS Task Priorities (higher = more important) ---
#define PRIO_WIFI_TASK       3
#define PRIO_API_TASK        2
#define PRIO_LOGIC_TASK      4
#define PRIO_ANIM_TASK       5
#define PRIO_DISPLAY_TASK    6
#define PRIO_SERIAL_TASK     2

// --- Core Pinning ---
// ESP32-C3 is single-core — pinning to core 1 would never run (no such core).
#define CORE_NETWORK         tskNO_AFFINITY   // WiFi + API tasks
#define CORE_RENDER          tskNO_AFFINITY   // Logic + Animation + Display tasks

// --- Colors (RGB565) ---
#define COLOR_BLACK          0x0000
#define COLOR_WHITE          0xFFFF
#define COLOR_BG             COLOR_BLACK   // Main background

// Gauge colors
#define COLOR_GAUGE_BG       0x18E3   // Dark gray #1A1A1A approx
#define COLOR_GAUGE_GREEN    0x3E08   // Bright green
#define COLOR_GAUGE_ORANGE   0xFC00   // Orange
#define COLOR_GAUGE_RED      0xC800   // Red
#define COLOR_GAUGE_YELLOW   0xFE00   // Yellow

// Text colors
#define COLOR_TEXT_PRIMARY   0xFFFF   // White
#define COLOR_TEXT_SECONDARY 0x7BEF   // Light gray
#define COLOR_TEXT_DIM       0x4208   // Dim gray

// WiFi icon colors
#define COLOR_WIFI_OK        0x3E08   // Green
#define COLOR_WIFI_OFF       0xC800   // Red
#define COLOR_WIFI_CONN      0xFE00   // Yellow (connecting)

// RGB565 helper macro
#define RGB565(r, g, b)  (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))
