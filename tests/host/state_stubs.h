#pragma once
// Test-side controls for the state machine shell stand-ins in state_stubs.cpp.
#include <stdint.h>
#include "../../src/state/app_state.h"
#include "../../src/display/view_model.h"

namespace HostState {
    void set_millis(uint32_t ms);
    void set_random(uint32_t value);            // what every esp_random() returns
    void set_hidden_activity(activity_t a);     // through the real Accounts slots
    void reset_accounts();                      // boot state: one Account, account 1 displayed
    int  inbox_lock_depth();                    // 0 when every lock was released
    int  inbox_lock_max_depth();                // 1 when the lock is never taken recursively
    void reset_log();
    void set_tr_echo(bool on);                  // I18n::tr returns "#<id>" instead of "text"

    // What the shell asked the engines to do (read-only for tests).
    extern int      anim_play_count;
    extern int      anim_last_played;           // anim_id_t, -1 = none
    extern int      anim_last_base;             // anim_id_t, -1 = none
    extern int      anim_last_queued;           // anim_id_t, -1 = none
    // What the machine told the screen, read from its published snapshot.
    bool        focus_on();
    const char *focus_text();
    int         gauge_mode();
    bool        usage_visible();
    int         brightness();
    const char *notification();         // the Notification line as published
    display_view_t snapshot();
    extern int      messenger_last_state;       // app_state_t, -1 = none
    // Every anim_id_t passed to AnimEngine::play, in order.
    extern int      played[16];
    extern int      played_n;
}
