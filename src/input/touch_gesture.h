#pragma once

#include <stdint.h>

// =============================================================
// Touch gesture recognizer — pure logic, no hardware, no Arduino.
//
// Fed one sample per poll (~30 Hz) by TouchInput; turns raw finger-down/up
// samples into one action per touch:
//
//   TOUCH_WAKE  The finger landed while the device was asleep. Fired on
//               touch-down and the rest of that touch is consumed, so the
//               waking touch can never also swap accounts.
//   TOUCH_SWAP  Toggle the displayed account. Fired on release: a horizontal
//               swipe of at least swipe_min_px anywhere, or a short tap on
//               the header strip. A tap anywhere else does nothing.
//
// Swaps are ignored unless 2+ accounts are served and focus mode is off,
// except that swipes also work on a per-account problem screen (swap_in_focus).
// The decision uses the context at release, so a state change mid-touch
// (e.g. the device falling asleep) cannot produce a stray swap.
// =============================================================

typedef enum : uint8_t {
    TOUCH_NONE = 0,
    TOUCH_WAKE,
    TOUCH_SWAP,
} touch_action_t;

typedef struct {
    bool    asleep;       // sleeping or yawning: any touch wakes
    bool    focus_mode;   // focus states ignore swipes and header taps...
    uint8_t accounts;     // accounts the daemon is serving (1 or 2)
    bool    swap_in_focus;// ...unless the focus screen is a per-account problem
                          // (login required): swipes still swap, taps do not,
                          // because the header strip is hidden on that screen
} touch_context_t;

typedef struct {
    int16_t swipe_min_px;   // horizontal travel that counts as a swipe
    int16_t tap_max_px;     // travel (either axis) a tap may drift
    int16_t header_h;       // header strip height from the top of the screen
} touch_config_t;

class TouchGesture {
public:
    explicit TouchGesture(const touch_config_t &cfg) : _cfg(cfg) {}

    // Consecutive failed reads ridden out before the touch counts as released.
    // ~30 Hz polling, so 3 misses is about 100 ms.
    static constexpr uint8_t MAX_BUS_ERRORS = 3;

    // The touch controller could not be read (I2C error): that says nothing
    // about the finger. Hold the touch as it was for a few polls; if the bus
    // stays dead, release it, judged on the last good sample.
    touch_action_t bus_error(const touch_context_t &ctx) {
        if (!_active) return TOUCH_NONE;
        if (_bus_errors < MAX_BUS_ERRORS) { _bus_errors++; return TOUCH_NONE; }
        return update(false, _x, _y, ctx);
    }

    touch_action_t update(bool down, int16_t x, int16_t y, const touch_context_t &ctx) {
        _bus_errors = 0;
        if (down) {
            if (!_active) {
                _active = true;
                _x0 = x; _y0 = y;
                _consumed = ctx.asleep;
                _x = x; _y = y;
                return _consumed ? TOUCH_WAKE : TOUCH_NONE;
            }
            _x = x; _y = y;
            return TOUCH_NONE;
        }

        if (!_active) return TOUCH_NONE;
        _active = false;
        if (_consumed) { _consumed = false; return TOUCH_NONE; }
        if (ctx.asleep || ctx.accounts < 2) return TOUCH_NONE;
        if (ctx.focus_mode && !ctx.swap_in_focus) return TOUCH_NONE;

        // The last down sample is the release point.
        const int16_t dx = _x - _x0, dy = _y - _y0;
        const int16_t adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;

        if (adx >= _cfg.swipe_min_px && adx > ady) return TOUCH_SWAP;
        if (!ctx.focus_mode && adx <= _cfg.tap_max_px && ady <= _cfg.tap_max_px && _y0 < _cfg.header_h) return TOUCH_SWAP;
        return TOUCH_NONE;
    }

private:
    touch_config_t _cfg;
    bool    _active = false;
    bool    _consumed = false;
    uint8_t _bus_errors = 0;
    int16_t _x0 = 0, _y0 = 0, _x = 0, _y = 0;
};
