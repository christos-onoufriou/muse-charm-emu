#ifndef CHARM_APP_H
#define CHARM_APP_H

#include <stdbool.h>
#include <stdint.h>
#include "../hal/charm_hal.h"
#include "charm_state.h"
#include "charm_audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Top-level Muse Charm Firmware Entrypoints
 * -----------------------------------------
 * Called identically by targets/macos/main_macos.m and targets/esp32/main/main_esp32.c.
 */

bool charm_app_init(const charm_hal_t *hal);
void charm_app_tick(void);

/* Optional control hooks (used by simulator keyboard shortcuts & automated tests) */
void charm_app_trigger_event(charm_event_t evt);
void charm_app_set_theme(charm_theme_id_t theme);
charm_state_t charm_app_get_state(void);
void charm_app_toggle_mic_mute(void);
void charm_app_toggle_echo(void);
void charm_app_get_audio_status(charm_audio_status_t *out);

#ifdef __cplusplus
}
#endif

#endif /* CHARM_APP_H */
