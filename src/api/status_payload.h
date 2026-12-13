#pragma once

#include <stddef.h>
#include <stdint.h>
#include "../state/app_state.h"   // app_state_t / activity_t enums only; no globals are touched

// =============================================================
// Status payload — the one place that reads the Daemon's JSON
//
// parse_status_payload() is pure: JSON text in, plain struct out. No globals,
// no logging, no Arduino. Every optional field has a presence flag, because
// the payload stays backward-compatible (ADR 0002) and a missing or
// wrongly-typed field must never be read as a value: unknown Usage is never 0%
// (ADR 0004). Applying the struct to the device is ApiClient's job.
// =============================================================

#define STATUS_LABEL_LEN  8
#define STATUS_ERR_LEN    24
#define STATUS_HS_LEN     5
#define STATUS_SRC_LEN    8
#define STATUS_LANG_LEN   3
#define STATUS_DET_LEN    32

// One Account: the flat top-level fields (account 1) or the nested "a2" object.
typedef struct {
    bool     has_s;   uint8_t  s;      // Session window usage %
    bool     has_sr;  uint32_t sr;     // Session reset countdown, minutes (negative on the wire -> 0)
    bool     has_w;   uint8_t  w;      // Weekly window usage %
    bool     has_wr;  uint32_t wr;     // Weekly reset countdown, minutes (negative on the wire -> 0)
    bool     has_ok;  bool     ok;
    bool     has_st;  bool     st;     // Stale
    bool     has_pi;  uint32_t pi;     // seconds until the next poll
    bool     has_lbl; char     lbl[STATUS_LABEL_LEN + 1];
    bool     has_err; char     err[STATUS_ERR_LEN];
    bool     has_hs;  char     hs[STATUS_HS_LEN];
    bool     has_act;
    activity_t act;                    // ACTIVITY_IDLE when absent or not a known work Activity
} status_account_t;

// What a "dbg_state" field asks of the state machine.
typedef enum : uint8_t {
    FORCE_NONE = 0,   // absent, or a key this firmware does not know
    FORCE_AUTO,       // "auto": hand control back
    FORCE_STATE       // force `forced_state`
} force_kind_t;

typedef struct {
    status_account_t account[2];       // [0] = flat fields, [1] = "a2"
    bool     has_a2;                   // a second Account is being served

    bool     has_twp; uint8_t twp;     // Thresholds
    bool     has_tlp; uint8_t tlp;
    bool     has_tcp; uint8_t tcp;
    bool     has_src; char src[STATUS_SRC_LEN];
    bool     has_lang; char lang[STATUS_LANG_LEN];
    bool     has_det; char det[STATUS_DET_LEN];   // belongs to account 1

    force_kind_t force;
    app_state_t  forced_state;         // valid when force == FORCE_STATE
} status_payload_t;

// Parses `json` (`len` bytes, not necessarily NUL-terminated). Returns false and
// leaves `out` zeroed when the text is not a JSON object. Partial payloads
// parse: absent or wrongly-typed fields simply have their has_ flag false.
bool parse_status_payload(const char *json, size_t len, status_payload_t &out);

// The key tables, exposed for tests and for anything that must agree with them.
activity_t status_activity_from_key(const char *key);   // unknown -> ACTIVITY_IDLE
app_state_t status_state_from_key(const char *key);      // unknown -> STATE_COUNT
