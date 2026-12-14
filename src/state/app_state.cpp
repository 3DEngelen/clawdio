#include "app_state.h"
#include "../config/config.h"

// =============================================================
// App State — state-animation mapping
// =============================================================

// State → Animation mapping table
static const state_anim_map_t _state_map[STATE_COUNT] = {
    // State                Primary Anim        Enter Anim          Backlight
    { STATE_BOOT,           ANIM_IDLE,          ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_WIFI_SETUP,     ANIM_CURIOUS,       ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_CONNECTING_WIFI, ANIM_THINKING,     ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_WIFI_FAILED,    ANIM_SAD,           ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_IDLE,           ANIM_IDLE,          ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_THINKING,       ANIM_THINKING,      ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_READING,        ANIM_READING,       ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_WORKING,        ANIM_WORKING,       ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_COMPILING,      ANIM_COMPILING,     ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_ANSWER_FINISHED, ANIM_HAPPY_EYES,   ANIM_SURPRISED,     BL_BRIGHTNESS_FULL },
    { STATE_LOW_TOKENS,     ANIM_LOW_TOKENS,    ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_SAD,            ANIM_SAD,           ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_ENDING,         ANIM_ENDING,        ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_OVERLOADED,     ANIM_OVERLOADED,    ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_ERROR,          ANIM_ERROR,         ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_RATE_LIMITED,   ANIM_OVERLOADED,    ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_LOGIN_REQUIRED, ANIM_CURIOUS,       ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_SLEEPING,       ANIM_SLEEPING,      ANIM_NONE,          BL_BRIGHTNESS_DIM  },
    { STATE_YAWNING,        ANIM_YAWNING,       ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_CELEBRATION,    ANIM_CELEBRATION,    ANIM_JUMPING_JOY,   BL_BRIGHTNESS_FULL },
    { STATE_HAPPY,          ANIM_HAPPY,         ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_LOVE,           ANIM_LOVE,          ANIM_NONE,          BL_BRIGHTNESS_FULL },
    { STATE_COOL,           ANIM_COOL,          ANIM_NONE,          BL_BRIGHTNESS_FULL },
};

const state_anim_map_t* get_state_anim_map(app_state_t state) {
    if (state >= STATE_COUNT) return nullptr;
    return &_state_map[state];
}
