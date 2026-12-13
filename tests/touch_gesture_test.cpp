// Host test for the touch gesture recognizer. No framework, no hardware:
//   g++ -std=c++17 -I src/input tests/touch_gesture_test.cpp -o touch_test && ./touch_test
#include <cstdio>
#include "touch_gesture.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static const touch_config_t CFG = { 40, 12, 40 };
static const touch_context_t TWO   = { false, false, 2 };
static const touch_context_t ONE   = { false, false, 1 };
static const touch_context_t FOCUS = { false, true,  2 };
static const touch_context_t ASLEEP = { true, false, 2 };
static const touch_context_t FOCUS_ACCT = { false, true, 2, true };  // login-required screen: swipes only

// One touch: down at (x0,y0), drag to (x1,y1), release. Returns the one
// action produced (WAKE on down or SWAP on release); NONE if neither fired.
static touch_action_t touch(TouchGesture &g, int x0, int y0, int x1, int y1,
                            const touch_context_t &down_ctx, const touch_context_t &up_ctx) {
    touch_action_t a = g.update(true, x0, y0, down_ctx);
    touch_action_t b = g.update(true, x1, y1, down_ctx);
    touch_action_t c = g.update(false, x1, y1, up_ctx);
    CHECK(b == TOUCH_NONE);
    if (a != TOUCH_NONE) { CHECK(c == TOUCH_NONE); return a; }
    return c;
}
static touch_action_t touch(TouchGesture &g, int x0, int y0, int x1, int y1, const touch_context_t &c) {
    return touch(g, x0, y0, x1, y1, c, c);
}

int main() {
    { TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 125, TWO) == TOUCH_SWAP); }   // swipe left
    { TouchGesture g(CFG); CHECK(touch(g, 60, 120, 120, 118, TWO) == TOUCH_SWAP); }    // swipe right
    { TouchGesture g(CFG); CHECK(touch(g, 100, 120, 130, 120, TWO) == TOUCH_NONE); }   // too short
    { TouchGesture g(CFG); CHECK(touch(g, 100, 100, 150, 200, TWO) == TOUCH_NONE); }   // mostly vertical
    { TouchGesture g(CFG); CHECK(touch(g, 100, 20, 102, 21, TWO) == TOUCH_SWAP); }     // header tap
    { TouchGesture g(CFG); CHECK(touch(g, 100, 120, 101, 121, TWO) == TOUCH_NONE); }   // tap elsewhere
    { TouchGesture g(CFG); CHECK(touch(g, 100, 39, 100, 39, TWO) == TOUCH_SWAP); }     // strip bottom edge
    { TouchGesture g(CFG); CHECK(touch(g, 100, 40, 100, 40, TWO) == TOUCH_NONE); }     // just below strip

    // Gating: one account and focus mode ignore everything.
    { TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 120, ONE) == TOUCH_NONE); }
    { TouchGesture g(CFG); CHECK(touch(g, 100, 20, 100, 20, ONE) == TOUCH_NONE); }
    { TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 120, FOCUS) == TOUCH_NONE); }
    { TouchGesture g(CFG); CHECK(touch(g, 100, 20, 100, 20, FOCUS) == TOUCH_NONE); }

    // A per-account problem screen (login required) is a focus screen too, but
    // the displayed account is the broken one, so a swipe must still get out of
    // it. The header strip is hidden there, so a header tap stays ignored.
    { TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 120, FOCUS_ACCT) == TOUCH_SWAP); }
    { TouchGesture g(CFG); CHECK(touch(g, 60, 120, 120, 118, FOCUS_ACCT) == TOUCH_SWAP); }
    { TouchGesture g(CFG); CHECK(touch(g, 100, 20, 100, 20, FOCUS_ACCT) == TOUCH_NONE); }
    { TouchGesture g(CFG); CHECK(touch(g, 100, 120, 101, 121, FOCUS_ACCT) == TOUCH_NONE); }
    // Still needs two accounts, and sleep still wins.
    { touch_context_t c = { false, true, 1, true }; TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 120, c) == TOUCH_NONE); }
    { touch_context_t c = { true, true, 2, true };  TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 120, c) == TOUCH_WAKE); }

    // Wake: fires on touch-down and the same touch never also swaps,
    // even a swipe or header tap that would otherwise qualify.
    { TouchGesture g(CFG); CHECK(touch(g, 100, 120, 101, 120, ASLEEP) == TOUCH_WAKE); }
    { TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 120, ASLEEP, TWO) == TOUCH_WAKE); }
    { TouchGesture g(CFG); CHECK(touch(g, 100, 20, 100, 20, ASLEEP, TWO) == TOUCH_WAKE); }
    // Wakes even with one account (no swap rights needed).
    { touch_context_t c = { true, false, 1 }; TouchGesture g(CFG); CHECK(touch(g, 5, 5, 5, 5, c) == TOUCH_WAKE); }

    // The touch after a wake works normally.
    { TouchGesture g(CFG);
      CHECK(touch(g, 100, 120, 100, 120, ASLEEP, TWO) == TOUCH_WAKE);
      CHECK(touch(g, 250, 120, 190, 120, TWO) == TOUCH_SWAP); }

    // Falling asleep mid-touch: release with asleep context must not swap.
    { TouchGesture g(CFG); CHECK(touch(g, 250, 120, 190, 120, TWO, ASLEEP) == TOUCH_NONE); }

    // Idle polls with no finger do nothing.
    { TouchGesture g(CFG); CHECK(g.update(false, 0, 0, TWO) == TOUCH_NONE); }

    // A swap fires once per touch, on release only.
    { TouchGesture g(CFG);
      CHECK(g.update(true, 250, 120, TWO) == TOUCH_NONE);
      CHECK(g.update(true, 190, 120, TWO) == TOUCH_NONE);
      CHECK(g.update(false, 190, 120, TWO) == TOUCH_SWAP);
      CHECK(g.update(false, 190, 120, TWO) == TOUCH_NONE); }

    // Bus glitches (failed I2C reads) are not finger-up: a few in a row are
    // ridden out so a swipe mid-glitch still completes with its full travel.
    { TouchGesture g(CFG);
      CHECK(g.update(true, 250, 120, TWO) == TOUCH_NONE);
      CHECK(g.bus_error(TWO) == TOUCH_NONE);
      CHECK(g.bus_error(TWO) == TOUCH_NONE);
      CHECK(g.update(true, 190, 120, TWO) == TOUCH_NONE);
      CHECK(g.update(false, 190, 120, TWO) == TOUCH_SWAP); }
    // A header tap interrupted by a glitch does not release early.
    { TouchGesture g(CFG);
      CHECK(g.update(true, 100, 20, TWO) == TOUCH_NONE);
      CHECK(g.bus_error(TWO) == TOUCH_NONE);
      CHECK(g.update(true, 100, 20, TWO) == TOUCH_NONE);
      CHECK(g.update(false, 0, 0, TWO) == TOUCH_SWAP); }
    // Glitch mid-swipe must not end the touch with small dx: no swap yet.
    { TouchGesture g(CFG);
      g.update(true, 250, 120, TWO);
      g.update(true, 245, 120, TWO);
      CHECK(g.bus_error(TWO) == TOUCH_NONE);
      g.update(true, 190, 120, TWO);
      CHECK(g.update(false, 0, 0, TWO) == TOUCH_SWAP); }
    // Failures count only when consecutive: a good read resets the streak.
    { TouchGesture g(CFG);
      g.update(true, 250, 120, TWO);
      for (int i = 0; i < 3; i++) { CHECK(g.bus_error(TWO) == TOUCH_NONE); g.update(true, 250, 120, TWO); }
      CHECK(g.update(false, 0, 0, TWO) == TOUCH_NONE); }
    // A persistent failure ends the touch (finger lifted / bus dead), judged
    // on the last good sample.
    { TouchGesture g(CFG);
      g.update(true, 250, 120, TWO);
      g.update(true, 190, 120, TWO);
      touch_action_t a = TOUCH_NONE;
      for (int i = 0; i < TouchGesture::MAX_BUS_ERRORS + 1; i++) {
          touch_action_t r = g.bus_error(TWO);
          if (r != TOUCH_NONE) a = r;
      }
      CHECK(a == TOUCH_SWAP);
      CHECK(g.bus_error(TWO) == TOUCH_NONE); }
    // Errors with no touch in progress are ignored, and never wake the device.
    { TouchGesture g(CFG);
      for (int i = 0; i < 10; i++) CHECK(g.bus_error(ASLEEP) == TOUCH_NONE);
      CHECK(g.update(true, 5, 5, ASLEEP) == TOUCH_WAKE); }

    if (failures == 0) std::puts("touch_gesture: all tests passed");
    return failures ? 1 : 0;
}
