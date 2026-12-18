#ifndef CHARM_STATE_H
#define CHARM_STATE_H

#include <stdbool.h>
#include <stdint.h>
#include "../hal/charm_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CHARM_STATE_LOCKED = 0,
    CHARM_STATE_IDLE,
    CHARM_STATE_LISTENING,
    CHARM_STATE_THINKING,
    CHARM_STATE_SPEAKING,
    CHARM_STATE_FIDGET
} charm_state_t;

typedef enum {
    CHARM_THEME_AURORA = 0,
    CHARM_THEME_SOLARIS,
    CHARM_THEME_EMERALD,
    CHARM_THEME_CYBER,
    CHARM_THEME_COUNT
} charm_theme_id_t;

typedef struct {
    const char *name;
    uint32_t    bg_hex;
    uint32_t    surface_hex;
    uint32_t    primary_hex;
    uint32_t    secondary_hex;
    uint32_t    eye_hex;
    uint32_t    text_hex;
    uint32_t    muted_hex;
} charm_theme_palette_t;

typedef enum {
    CHARM_EVT_NONE = 0,
    CHARM_EVT_UNLOCK,
    CHARM_EVT_LOCK,
    CHARM_EVT_PTT_START,
    CHARM_EVT_PTT_END,
    CHARM_EVT_AVATAR_TAP,
    CHARM_EVT_CYCLE_THEME,
    CHARM_EVT_OPEN_FIDGET,
    CHARM_EVT_EXIT_FIDGET,
    CHARM_EVT_INTERRUPT
} charm_event_t;

typedef struct {
    charm_state_t      state;
    charm_state_t      prev_state;
    charm_theme_id_t   theme;
    uint32_t           state_entered_ms;
    uint32_t           now_ms;

    /* Biometric unlock hold progress (0..100) */
    uint8_t            unlock_progress;

    /* Avatar reaction timer (happy wink/blush when tapped) */
    uint32_t           happy_until_ms;

    /* Live or simulated audio envelope (0..100) + 5-band equalizer */
    uint8_t            audio_level;
    uint8_t            eq_bands[5];
    bool               live_audio;
    bool               vad_active;
    bool               playing_echo;

    /* Current user prompt / assistant reply caption */
    uint8_t            reply_index;
    const char        *caption_title;
    const char        *caption_body;
    char               dynamic_caption[64];

    /* Latest telemetry from HAL */
    charm_power_info_t power;

    /* Side-button gesture tracker (internal) */
    bool               btn_was_down;
    bool               fp_was_down;
    uint32_t           btn_down_ms;
    uint32_t           btn_last_release_ms;
    uint32_t           fp_down_ms;
    bool               btn_hold_fired;
    bool               fp_unlock_fired;
} charm_model_t;

const charm_theme_palette_t *charm_theme_get(charm_theme_id_t id);
const char *charm_state_name(charm_state_t state);

void charm_model_init(charm_model_t *m, uint32_t now_ms);
bool charm_model_dispatch(charm_model_t *m, charm_event_t evt, const charm_hal_t *hal);
void charm_model_update(charm_model_t *m, uint32_t now_ms, const charm_hal_t *hal);
void charm_model_process_buttons(charm_model_t *m,
                                 const charm_button_state_t *btn,
                                 uint32_t now_ms,
                                 const charm_hal_t *hal);

#ifdef __cplusplus
}
#endif

#endif /* CHARM_STATE_H */
