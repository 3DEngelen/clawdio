// Host stand-ins for the firmware pieces the display code links against but a
// layout render does not need for real: clock, Accounts (no FreeRTOS lock),
// sprite allocation, the shared app data, and a libm-independent atan2f.
#include "Arduino.h"
#include "host_stubs.h"
#include "../../src/state/app_state.h"
#include "../../src/state/accounts.h"
#include "../../src/utils/sprite_alloc.h"
#include "../../src/config/config.h"

#include <stdlib.h>

HostSerial Serial;
app_data_t g_app_data;

static uint32_t g_now = 0;
uint32_t millis() { return g_now; }
void Host::set_millis(uint32_t ms) { g_now = ms; }

// --- Accounts ---
static account_t g_slots[ACCOUNT_MAX];
static uint8_t g_count = 1, g_displayed = 0;
static bool g_attention = false;

void Host::set_accounts(uint8_t count, uint8_t displayed, const char *label, bool hidden_attention) {
    g_count = count; g_displayed = displayed; g_attention = hidden_attention;
    strncpy(g_slots[displayed].label, label, ACCOUNT_LABEL_LEN);
    g_slots[displayed].label[ACCOUNT_LABEL_LEN] = '\0';
}
void Accounts::lock() {}
void Accounts::unlock() {}
account_t &Accounts::slot(uint8_t i) { return g_slots[i]; }
uint8_t Accounts::count() { return g_count; }
uint8_t Accounts::displayed() { return g_displayed; }
bool Accounts::hidden_needs_attention() { return g_attention; }

// --- SpriteAlloc ---
size_t SpriteAlloc::frame_bytes() { return SPRITE_FRAME_BYTES; }
uint16_t *SpriteAlloc::alloc_display_buffer() { return (uint16_t *)calloc(1, SPRITE_FRAME_BYTES); }
uint16_t *SpriteAlloc::alloc_decode_buffer() { return (uint16_t *)calloc(1, SPRITE_FRAME_BYTES); }

// --- atan2f, arithmetic only (+ - * /, exact IEEE), see host_prelude.h ---
// atan(t) for t in [0,1]: fold t above tan(15 deg) with the 30 degree identity,
// then a Taylor series in double (|t| <= tan 15 deg, so 40 terms is far past float).
static double atan_unit(double t) {
    const double pi = 3.14159265358979323846;
    const double c = 0.57735026918962576451;        // tan(30 deg)
    double add = 0.0;
    if (t > 0.26794919243112270647) { t = (t - c) / (1.0 + t * c); add = pi / 6.0; }
    double t2 = t * t, term = t, sum = 0.0;
    for (int k = 0; k < 40; k++) { sum += term / (2 * k + 1) * ((k & 1) ? -1.0 : 1.0); term *= t2; }
    return add + sum;
}
float host_atan2f(float fy, float fx) {
    const double pi = 3.14159265358979323846;
    double y = fy, x = fx;
    if (x == 0.0 && y == 0.0) return 0.0f;
    double ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, a;
    if (ax >= ay) a = atan_unit(ay / ax); else a = pi / 2.0 - atan_unit(ax / ay);
    if (x < 0) a = pi - a;
    if (y < 0) a = -a;
    return (float)a;
}
