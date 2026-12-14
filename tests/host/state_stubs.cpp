// Host stand-ins for what state_machine.cpp links against besides its own logic:
// clock, random, the engines it commands (recorded, never drawn), Accounts'
// hidden activity and the i18n lookup. app_state.cpp (the real state-to-animation
// map and g_app_data) is linked as it is.
#include "Arduino.h"
#include "state_stubs.h"
#include "../../src/state/accounts.h"
#include "../../src/animation/anim_engine.h"
#include "../../src/display/display_engine.h"
#include "../../src/display/contextual_messenger.h"
#include "../../src/i18n/i18n.h"

HostSerial Serial;

static uint32_t g_now = 0, g_rand = 1;
static activity_t g_hidden = ACTIVITY_IDLE;
uint32_t millis() { return g_now; }
uint32_t esp_random() { return g_rand; }
void HostState::set_millis(uint32_t ms) { g_now = ms; }
void HostState::set_random(uint32_t v) { g_rand = v; }
void HostState::set_hidden_activity(activity_t a) { g_hidden = a; }
activity_t Accounts::hidden_activity() { return g_hidden; }

int  HostState::anim_play_count = 0, HostState::anim_last_played = -1, HostState::anim_last_base = -1,
     HostState::anim_last_queued = -1, HostState::focus_set_count = 0, HostState::gauge_mode = -1,
     HostState::brightness = -1, HostState::messenger_last_state = -1;
bool HostState::focus_on = false, HostState::usage_visible = true;
char HostState::focus_text[64] = "";
int  HostState::played[16];
int  HostState::played_n = 0;

void HostState::reset_log() {
    anim_play_count = 0; anim_last_played = anim_last_base = anim_last_queued = -1;
    focus_set_count = 0; messenger_last_state = -1; played_n = 0;
}

void AnimEngine::play(anim_id_t id, bool) {
    HostState::anim_play_count++;
    HostState::anim_last_played = id;
    if (HostState::played_n < 16) HostState::played[HostState::played_n++] = id;
}
void AnimEngine::queue(anim_id_t id) { HostState::anim_last_queued = id; }
void AnimEngine::set_base_anim(anim_id_t id) { HostState::anim_last_base = id; }

void DisplayEngine::set_focus_mode(bool on, const char *text) {
    HostState::focus_set_count++;
    HostState::focus_on = on;
    strncpy(HostState::focus_text, text, sizeof(HostState::focus_text) - 1);
    HostState::focus_text[sizeof(HostState::focus_text) - 1] = '\0';
}
void DisplayEngine::set_gauge_mode(uint8_t m) { HostState::gauge_mode = m; }
void DisplayEngine::set_usage_visible(bool v) { HostState::usage_visible = v; }
void DisplayEngine::set_brightness(uint8_t b) { HostState::brightness = b; }

void ContextualMessenger::on_state_change(app_state_t s) { HostState::messenger_last_state = s; }

const char *I18n::tr(i18n_id_t) { return "text"; }
