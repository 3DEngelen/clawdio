#include "contextual_messenger.h"
#include "../state/state_machine.h"
#include "../i18n/i18n.h"
#include "../wifi/wifi_provisioning.h"
#include <Arduino.h>
#include <string.h>

namespace ContextualMessenger {

    static uint32_t _last_rotate_ms = 0;
    static uint8_t _msg_index = 0;
    static app_state_t _current_state = STATE_BOOT;

    // Once a device-level language preference is saved (via the setup portal's
    // language toggle), the I18n language is fixed to it. Until then, nobody
    // knows what language the person setting this device up reads — so the
    // pre-connection states (boot/connecting/wifi setup) cycle through
    // every compiled-in language instead of silently picking one.
    static bool _lang_locked = false;

    static bool _is_pre_connection_state(app_state_t state) {
        return state == STATE_BOOT || state == STATE_CONNECTING_WIFI || state == STATE_WIFI_SETUP;
    }

    static bool _is_activity_state(app_state_t state) {
        return state == STATE_THINKING || state == STATE_READING ||
               state == STATE_WORKING || state == STATE_COMPILING;
    }

    // Time between message rotations (ms)
    static const uint32_t ROTATE_INTERVAL_MS = 4000;

    // The messenger runs in the logic task and only ASKS for lines: the Notification line's owner
    // (StateMachine::line(), notification_line.h) decides what is shown. Narration is the lowest
    // priority and Detail the next one, so a problem notice or a link message is never overwritten
    // by the rotation below, and the line does not flicker between writers.
    static void _ask(notif_prio_t prio, const char* text) {
        StateMachine::line().set(prio, text, millis());
    }

    // Real, specific detail from the daemon (e.g. "Lendo main.py") beats the generic canned
    // message ("Lendo...") whenever it's available while an activity state shows: this is what makes
    // the mascot feel like it knows what it's doing instead of just narrating its own state name.
    // Returns true while a Detail text is up.
    static bool _sync_detail() {
        const char* detail = StateMachine::activity_detail();
        if (_is_activity_state(_current_state) && detail[0] != '\0') {
            _ask(NOTIF_DETAIL, detail);
            return true;
        }
        _ask(NOTIF_DETAIL, "");
        return false;
    }

    // Each state the mascot narrates owns a run of consecutive string ids in
    // src/i18n/lang_en.cpp (first id + how many). The text itself comes from
    // I18n::tr() on every call, so a language change shows up live; a language
    // that lacks a line falls back to the English one.
    typedef struct { i18n_id_t first; uint8_t count; } msg_group_t;

    static const msg_group_t G_IDLE       = { S_IDLE_0, 4 };
    static const msg_group_t G_THINKING   = { S_THINKING_0, 3 };
    static const msg_group_t G_WORKING    = { S_WORKING_0, 3 };
    static const msg_group_t G_READING    = { S_READING_0, 3 };
    static const msg_group_t G_COMPILING  = { S_COMPILING_0, 3 };
    static const msg_group_t G_SLEEPING   = { S_SLEEPING_0, 3 };
    static const msg_group_t G_SAD        = { S_SAD_0, 2 };
    static const msg_group_t G_ERROR      = { S_ERROR_0, 3 };
    static const msg_group_t G_RATELIM    = { S_RATELIM_0, 3 };
    static const msg_group_t G_LOGIN      = { S_LOGIN_0, 3 };
    static const msg_group_t G_CONNECTING = { S_CONNECTING_0, 3 };
    static const msg_group_t G_SETUP      = { S_SETUP_0, 4 };
    static const msg_group_t G_MORNING    = { S_MORNING_0, 2 };
    static const msg_group_t G_AFTERNOON  = { S_AFTERNOON_0, 2 };
    static const msg_group_t G_EVENING    = { S_EVENING_0, 2 };
    static const msg_group_t G_CELEBRATE  = { S_CELEBRATE_0, 2 };
    static const msg_group_t G_COOL       = { S_COOL_0, 2 };

    static const msg_group_t* get_group_for_state(app_state_t state) {
        switch (state) {
            case STATE_IDLE: return &G_IDLE;
            case STATE_THINKING: return &G_THINKING;
            case STATE_WORKING: return &G_WORKING;
            case STATE_READING: return &G_READING;
            case STATE_COMPILING: return &G_COMPILING;
            case STATE_SLEEPING: return &G_SLEEPING;
            case STATE_LOW_TOKENS:
            case STATE_SAD: return &G_SAD;
            case STATE_ERROR: return &G_ERROR;
            case STATE_RATE_LIMITED: return &G_RATELIM;
            case STATE_LOGIN_REQUIRED: return &G_LOGIN;
            case STATE_CONNECTING_WIFI: return &G_CONNECTING;
            case STATE_WIFI_SETUP: return &G_SETUP;
            case STATE_LOVE: {
                time_t now;
                struct tm timeinfo;
                time(&now);
                localtime_r(&now, &timeinfo);

                if (timeinfo.tm_year > (2020 - 1900)) { // time is set
                    if (timeinfo.tm_hour < 12) return &G_MORNING;
                    if (timeinfo.tm_hour < 18) return &G_AFTERNOON;
                    return &G_EVENING;
                }

                // Default if time not set
                return &G_MORNING;
            }
            case STATE_CELEBRATION: return &G_CELEBRATE;
            case STATE_COOL: return &G_COOL;
            default: return nullptr;
        }
    }

    // Message `index` of the state's group in the current language, or
    // nullptr if the state has no messages. `count` receives the group size.
    static const char* get_message(app_state_t state, uint8_t index, uint8_t& count) {
        const msg_group_t* g = get_group_for_state(state);
        if (!g) { count = 0; return nullptr; }
        count = g->count;
        return I18n::tr((i18n_id_t)(g->first + index % g->count));
    }

    void init() {
        _last_rotate_ms = millis();
        _msg_index = 0;

        char saved_lang[3];
        if (WifiProvisioning::has_lang_pref() && WifiProvisioning::get_lang_pref(saved_lang, sizeof(saved_lang))) {
            I18n::set_lang(I18n::normalize(saved_lang));
            _lang_locked = true;
        }
    }

    void on_state_change(app_state_t new_state) {
        _current_state = new_state;
        _msg_index = 0;
        _last_rotate_ms = millis();

        uint8_t count;
        const char* msg = get_message(_current_state, 0, count);
        _ask(NOTIF_NARRATION, (msg && count > 0) ? msg : "");
        _sync_detail();
    }

    void tick() {
        // Detail updates live as soon as it changes rather than waiting for the canned
        // rotation's 4s cadence, and the rotation stays quiet while it is up.
        if (_sync_detail()) return;

        uint32_t now = millis();
        if (now - _last_rotate_ms >= ROTATE_INTERVAL_MS) {
            _last_rotate_ms = now;

            // No saved preference yet - cycle through the compiled-in languages
            // each rotation on the states a first-time setup actually sees, so
            // it reads in *some* language the person understands.
            if (!_lang_locked && _is_pre_connection_state(_current_state)) {
                char cur[3];
                I18n::get_lang(cur);
                I18n::set_lang(I18n::next(cur));
            }

            uint8_t count;
            const char* msg = get_message(_current_state, _msg_index, count);

            if (msg && count > 0) {
                _msg_index = (_msg_index + 1) % count;
                msg = get_message(_current_state, _msg_index, count);
                _ask(NOTIF_NARRATION, msg);

                // If it's a focus mode state that requires rotation (like WIFI_SETUP)
                if (_current_state == STATE_WIFI_SETUP || _current_state == STATE_CONNECTING_WIFI) {
                    StateMachine::show_focus_text(msg);
                }
            }
        }
    }

} // namespace ContextualMessenger
