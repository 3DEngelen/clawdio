#pragma once

// =============================================================
// Touch Input — Core2 only (FT6336 via the panel backend)
//
// poll() is called once per frame from the display task, the only task that
// touches the panel and the touch controller. It turns touches into account
// swaps and wake requests (see touch_gesture.h). On boards without touch
// (HAS_TOUCH unset in board_layout.h) it is an empty inline and no touch
// code is compiled.
// =============================================================

#include "../config/config.h"

#if defined(HAS_TOUCH) && HAS_TOUCH
namespace TouchInput {
    void poll();
}
#else
namespace TouchInput {
    inline void poll() {}
}
#endif
