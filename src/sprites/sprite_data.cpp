#include "sprites/sprite_data.h"
#include "animation/anim_types.h"

// =============================================================
// Sprite Data
// =============================================================
// Real sprite sheets converted from imgs/*.png via
// assets/converter/build_sprites.py (see assets/generated/). Each env puts its
// board's sprite directory on the include path, hence the bare names.
//
// 3 states have no dedicated art yet (COMPILING, READING, SAD) and
// fall back to a visually/semantically close sibling animation until
// dedicated art is generated for them.
// =============================================================

#include "sprite_idle.h"
#include "sprite_look_left.h"
#include "sprite_look_right.h"
#include "sprite_blink.h"
#include "sprite_happy_eyes.h"
#include "sprite_curious.h"
#include "sprite_thinking.h"
#include "sprite_working.h"
#include "sprite_surprised.h"
#include "sprite_cool.h"
#include "sprite_happy.h"
#include "sprite_jumping_joy.h"
#include "sprite_celebration.h"
#include "sprite_love.h"
#include "sprite_low_tokens.h"
#include "sprite_ending.h"
#include "sprite_overloaded.h"
#include "sprite_angry.h"
#include "sprite_error.h"
#include "sprite_sleeping.h"
#include "sprite_yawning.h"

const sprite_sheet_t* sprite_get_sheet(anim_id_t anim_id) {
    switch (anim_id) {
        case ANIM_IDLE:         return &sprite_idle_sheet;
        case ANIM_LOOK_LEFT:    return &sprite_look_left_sheet;
        case ANIM_LOOK_RIGHT:   return &sprite_look_right_sheet;
        case ANIM_BLINK:        return &sprite_blink_sheet;
        case ANIM_HAPPY_EYES:   return &sprite_happy_eyes_sheet;
        case ANIM_CURIOUS:      return &sprite_curious_sheet;
        case ANIM_THINKING:     return &sprite_thinking_sheet;
        case ANIM_WORKING:      return &sprite_working_sheet;
        case ANIM_COMPILING:    return &sprite_working_sheet;   // TODO: no dedicated art yet
        case ANIM_READING:      return &sprite_thinking_sheet;  // TODO: no dedicated art yet
        case ANIM_SURPRISED:    return &sprite_surprised_sheet;
        case ANIM_COOL:         return &sprite_cool_sheet;
        case ANIM_HAPPY:        return &sprite_happy_sheet;
        case ANIM_JUMPING_JOY:  return &sprite_jumping_joy_sheet;
        case ANIM_CELEBRATION:  return &sprite_celebration_sheet;
        case ANIM_LOVE:         return &sprite_love_sheet;
        case ANIM_LOW_TOKENS:   return &sprite_low_tokens_sheet;
        case ANIM_ENDING:       return &sprite_ending_sheet;
        case ANIM_SAD:          return &sprite_ending_sheet;    // TODO: no dedicated art yet
        case ANIM_OVERLOADED:   return &sprite_overloaded_sheet;
        case ANIM_ANGRY:        return &sprite_angry_sheet;
        case ANIM_ERROR:        return &sprite_error_sheet;
        case ANIM_SLEEPING:     return &sprite_sleeping_sheet;
        case ANIM_YAWNING:      return &sprite_yawning_sheet;
        default:                return nullptr;
    }
}
