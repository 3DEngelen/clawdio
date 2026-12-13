#pragma once

#include <stdint.h>
#include "app_state.h"

// =============================================================
// Accounts — up to two Claude accounts, one displayed at a time
//
// The daemon sends account 1 as the flat payload fields and an optional
// account 2 as the nested "a2" object. Each account keeps its own slot here.
// Everything else (state machine, mascot, gauges) stays single-instance and
// reads g_app_data: bind() copies the displayed slot into it, so switching
// accounts re-derives LOW_TOKENS/SAD/ENDING and the animation with no other
// change. Boot shows account 1; the choice is not persisted.
// =============================================================

#define ACCOUNT_MAX        2
#define ACCOUNT_LABEL_LEN  8   // wire labels are at most 8 characters

typedef struct {
    uint8_t    session_pct;
    uint32_t   session_reset_min;
    uint8_t    weekly_pct;
    uint32_t   weekly_reset_min;
    bool       valid;           // 'ok'
    bool       stale;           // 'st'
    activity_t activity;
    char       err[24];         // daemon error code ("rate_limit", "no_token"...)
    char       hs[5];           // 'hs': usage-source health "ok"|"deg"|"down" ("" = old daemon)
    uint32_t   poll_sec;        // 'pi': seconds until the next poll (0 = unknown)
    char       label[ACCOUNT_LABEL_LEN + 1];
} account_t;

namespace Accounts {

    // The slots, the displayed index and g_app_data's bound copy are written
    // by the poll task (parser) and by the display task (touch swap) and read
    // by both. One recursive mutex guards them: every function below takes it
    // itself, and a caller that needs several steps to be atomic (the parser:
    // fill slots, bind, publish; the header reading a label) holds a Guard
    // across them. Never block while holding it.
    void lock();
    void unlock();
    struct Guard {
        Guard()  { lock(); }
        ~Guard() { unlock(); }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
    };

    // Mutable slot for the parser to fill (index 0 or 1). The reference is
    // only safe to use while holding a Guard.
    account_t& slot(uint8_t index);

    // Number of accounts the daemon is serving (1 or 2). Shrinking to 1
    // while account 2 is displayed falls back to account 1.
    void    set_count(uint8_t n);
    uint8_t count();
    uint8_t displayed();

    // Choose the displayed account. Returns false (and changes nothing) if
    // the index is out of range or already displayed. Takes effect on the
    // screen immediately once the daemon link is up.
    bool select(uint8_t index);

    // Copy the displayed slot into g_app_data (tokens, activity, last_error).
    void bind();

    // Push g_app_data's tokens and per-account problem notice to the display.
    void publish();

    // Whether the daemon was reachable on the last poll. While it is not,
    // select() only moves the index; the next successful poll rebinds.
    void set_link_ok(bool ok);

    // Header dot: the account that is NOT displayed is working or at a limit.
    // Always false with one account.
    bool hidden_needs_attention();

    // The hidden account's work activity (ACTIVITY_IDLE with one account, or
    // when it is only logged out / erroring / rate limited). The
    // state machine uses it so the device sleeps only when both are idle and
    // wakes on activity from either.
    activity_t hidden_activity();

} // namespace Accounts
