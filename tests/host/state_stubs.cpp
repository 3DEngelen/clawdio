// Host stand-ins for what state_machine.cpp links against besides its own logic:
// clock, random, the animation engine it commands (recorded) and the i18n lookup. What
// the machine tells the screen is read back from its published snapshot (the display engine
// is not linked at all). app_state.cpp (the real state-to-animation map) is linked as it is.
#include "Arduino.h"
#include "state_stubs.h"
#include "../../src/state/accounts.h"
#include "../../src/state/inbox_lock.h"
#include "../../src/animation/anim_engine.h"
#include "../../src/state/state_machine.h"
#include "../../src/display/contextual_messenger.h"
#include "../../src/i18n/i18n.h"

HostSerial Serial;

static uint32_t g_now = 0, g_rand = 1;
uint32_t millis() { return g_now; }
uint32_t esp_random() { return g_rand; }
void HostState::set_millis(uint32_t ms) { g_now = ms; }
void HostState::set_random(uint32_t v) { g_rand = v; }
// Accounts is the real accounts.cpp (freertos shim, no-op locking). The hidden Account's
// activity is set through its slot, like the parser would.
void HostState::reset_accounts() {
    for (uint8_t i = 0; i < ACCOUNT_MAX; i++) Accounts::slot(i) = account_t();
    Accounts::set_count(1);
    Accounts::set_link_ok(false);
}
void HostState::set_hidden_activity(activity_t a) {
    if (a == ACTIVITY_IDLE) { Accounts::set_count(1); return; }
    Accounts::set_count(2);
    Accounts::slot(1).activity = a;
}

// The inbox lock seam: a plain counting lock instead of the firmware's FreeRTOS critical section.
static int g_lock_depth = 0, g_lock_max = 0;
static void host_lock(void *) { if (++g_lock_depth > g_lock_max) g_lock_max = g_lock_depth; }
static void host_unlock(void *) { --g_lock_depth; }
const inbox_lock_t &inbox_platform_lock() {
    static const inbox_lock_t l = { host_lock, host_unlock, nullptr };
    return l;
}
int HostState::inbox_lock_depth() { return g_lock_depth; }
int HostState::inbox_lock_max_depth() { return g_lock_max; }

int  HostState::anim_play_count = 0, HostState::anim_last_played = -1, HostState::anim_last_base = -1,
     HostState::anim_last_queued = -1, HostState::messenger_last_state = -1;
int  HostState::played[16];
int  HostState::played_n = 0;

void HostState::reset_log() {
    anim_play_count = 0; anim_last_played = anim_last_base = anim_last_queued = -1;
    messenger_last_state = -1; played_n = 0;
}

// What the screen would be told: the published snapshot, as the display task reads it.
static display_view_t snap() { display_view_t v; StateMachine::read_snapshot(v); return v; }
bool        HostState::focus_on()       { return snap().focus; }
const char *HostState::focus_text()     { static display_view_t v; v = snap(); return v.focus_text; }
int         HostState::gauge_mode()     { return snap().gauge_mode; }
bool        HostState::usage_visible()  { return snap().usage_visible; }
int         HostState::brightness()     { return snap().brightness; }
const char *HostState::notification()   { static display_view_t v; v = snap(); return v.notification; }
display_view_t HostState::snapshot()    { return snap(); }

void AnimEngine::play(anim_id_t id, bool) {
    HostState::anim_play_count++;
    HostState::anim_last_played = id;
    if (HostState::played_n < 16) HostState::played[HostState::played_n++] = id;
}
void AnimEngine::queue(anim_id_t id) { HostState::anim_last_queued = id; }
void AnimEngine::set_base_anim(anim_id_t id) { HostState::anim_last_base = id; }

void ContextualMessenger::on_state_change(app_state_t s) { HostState::messenger_last_state = s; }

static bool g_tr_echo = false;
void HostState::set_tr_echo(bool on) { g_tr_echo = on; }
// Default "text" for every id; with the echo on, "#<id>" so a test can tell which message showed.
const char *I18n::tr(i18n_id_t id) {
    static char ring[4][16]; static int next = 0;
    if (!g_tr_echo) return "text";
    char *b = ring[next]; next = (next + 1) % 4;
    snprintf(b, sizeof(ring[0]), "#%d", (int)id);
    return b;
}
static char g_lang[3] = "en";
void I18n::set_lang(const char *code) { strncpy(g_lang, code, 2); g_lang[2] = '\0'; }
void I18n::get_lang(char out[3]) { memcpy(out, g_lang, 3); }
