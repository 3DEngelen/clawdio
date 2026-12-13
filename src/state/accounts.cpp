#include "accounts.h"
#include "../display/display_engine.h"
#include "../i18n/i18n.h"
#include "../display/health_view.h"

#include <stdio.h>
#include <string.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// =============================================================
// Accounts Implementation
// =============================================================

static account_t _slots[ACCOUNT_MAX];
static uint8_t   _count = 1;
static uint8_t   _displayed = 0;
static bool      _link_ok = false;

static SemaphoreHandle_t _mutex() {
    static SemaphoreHandle_t m = xSemaphoreCreateRecursiveMutex();
    return m;
}
void Accounts::lock()   { xSemaphoreTakeRecursive(_mutex(), portMAX_DELAY); }
void Accounts::unlock() { xSemaphoreGiveRecursive(_mutex()); }

static bool _is_login_error(const char *err) {
    return strcmp(err, "token_expired") == 0 || strcmp(err, "no_token") == 0;
}

account_t& Accounts::slot(uint8_t index) {
    return _slots[index < ACCOUNT_MAX ? index : 0];
}

void Accounts::set_count(uint8_t n) {
    Guard g;
    _count = (n >= 2) ? 2 : 1;
    if (_displayed >= _count) _displayed = 0;
}

uint8_t Accounts::count()     { Guard g; return _count; }
uint8_t Accounts::displayed() { Guard g; return _displayed; }

void Accounts::set_link_ok(bool ok) {
    Guard g;
    _link_ok = ok;
    // Without a live daemon nobody is "working": a stale THINKING on the
    // hidden account must not keep the device awake forever.
    if (!ok) {
        for (uint8_t i = 0; i < ACCOUNT_MAX; i++) _slots[i].activity = ACTIVITY_IDLE;
    }
}

void Accounts::bind() {
    Guard g;
    const account_t &a = _slots[_displayed];
    token_data_t &t = g_app_data.tokens;
    t.session_pct       = a.session_pct;
    t.session_reset_min = a.session_reset_min;
    t.weekly_pct        = a.weekly_pct;
    t.weekly_reset_min  = a.weekly_reset_min;
    t.valid             = a.valid;
    // A down source has no fresh reading: keep the last one, dimmed and "~"-marked.
    t.stale             = a.stale || health_forces_stale(a.hs);
    g_app_data.activity = a.activity;
    strncpy(g_app_data.last_error, a.err, sizeof(g_app_data.last_error) - 1);
    g_app_data.last_error[sizeof(g_app_data.last_error) - 1] = '\0';
    // 'det' (what Claude is doing) only exists for account 1.
    if (_displayed != 0) g_app_data.activity_detail[0] = '\0';
}

void Accounts::publish() {
    Guard g;
    const token_data_t &t = g_app_data.tokens;

    // Feed raw session+weekly telemetry to the display engine - it alone
    // decides which pair of values to render, so label/number/arc/timer can
    // never end up showing mismatched data.
    DisplayEngine::update_tokens(t);

    const health_notice_t hn = health_notice(_slots[_displayed].hs, g_app_data.last_error);

    if (!t.valid && _is_login_error(g_app_data.last_error)) {
        DisplayEngine::update_notification(I18n::tr(S_LOGIN_0));
    } else if (hn == HN_TOKEN_EXPIRED) {
        DisplayEngine::update_notification(I18n::tr(S_SRC_TOKEN));
    } else if (hn == HN_RATE_LIMITED) {
        const uint32_t mins = health_retry_minutes(_slots[_displayed].poll_sec);
        char buf[40];
        if (mins) snprintf(buf, sizeof(buf), I18n::tr(S_SRC_RATE), (unsigned)mins);
        else      snprintf(buf, sizeof(buf), "%s", I18n::tr(S_SRC_RATE_SOON));
        DisplayEngine::update_notification(buf);
    } else if (hn == HN_DOWN) {
        DisplayEngine::update_notification(I18n::tr(S_SRC_DOWN));
    } else if (!t.valid && !t.stale) {
        DisplayEngine::update_notification(I18n::tr(S_AUTH_FAILED));
    } else if (t.stale) {
        DisplayEngine::update_notification(I18n::tr(S_DATA_STALE));
    } else if (hn == HN_DEGRADED) {
        DisplayEngine::update_notification(I18n::tr(S_SRC_DEGRADED));  // small marker: fallback source
    } else {
        DisplayEngine::update_notification("");
    }
}

bool Accounts::select(uint8_t index) {
    Guard g;
    if (index >= _count || index == _displayed) return false;
    _displayed = index;
    if (_link_ok) {
        bind();
        publish();
    }
    return true;
}

activity_t Accounts::hidden_activity() {
    Guard g;
    if (_count < 2) return ACTIVITY_IDLE;
    // Only real work counts. A logged-out or erroring hidden account is a
    // problem, not activity, and must not keep the device awake.
    switch (_slots[1 - _displayed].activity) {
        case ACTIVITY_THINKING:
        case ACTIVITY_READING:
        case ACTIVITY_WRITING:
        case ACTIVITY_BUILDING:
        case ACTIVITY_DONE:
            return _slots[1 - _displayed].activity;
        default:
            return ACTIVITY_IDLE;
    }
}

bool Accounts::hidden_needs_attention() {
    Guard g;
    if (_count < 2) return false;
    const account_t &a = _slots[1 - _displayed];
    switch (a.activity) {
        case ACTIVITY_THINKING:
        case ACTIVITY_READING:
        case ACTIVITY_WRITING:
        case ACTIVITY_BUILDING:
        case ACTIVITY_RATE_LIMIT:
            return true;
        default:
            break;
    }
    return a.valid && a.session_pct >= g_app_data.tokens.critical_pct;
}
