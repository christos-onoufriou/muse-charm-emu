#ifndef CHARM_AVATAR_H
#define CHARM_AVATAR_H

#include "lvgl.h"
#include "charm_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    lv_obj_t *stage;
    lv_obj_t *pulse_ring;
    lv_obj_t *aura_ring;
    lv_obj_t *orbit_arc;
    lv_obj_t *body;
    lv_obj_t *sheen;
    lv_obj_t *accessory_l;
    lv_obj_t *accessory_r;
    lv_obj_t *eye_l;
    lv_obj_t *eye_r;
    lv_obj_t *glint_l;
    lv_obj_t *glint_r;
    lv_obj_t *blush_l;
    lv_obj_t *blush_r;
    lv_obj_t *eq_bars[5];

    int32_t   stage_size;
    int16_t   gaze_x;
    int16_t   gaze_y;
    int16_t   target_gaze_x;
    int16_t   target_gaze_y;
    uint32_t  next_blink_ms;
    uint32_t  blink_end_ms;
    charm_theme_id_t applied_theme;
    bool      theme_initialized;
} charm_avatar_t;

void charm_avatar_create(charm_avatar_t *av, lv_obj_t *parent, int32_t stage_size);
void charm_avatar_set_gaze_target(charm_avatar_t *av, int16_t dx_px, int16_t dy_px);
void charm_avatar_update(charm_avatar_t *av, const charm_model_t *m);

#ifdef __cplusplus
}
#endif

#endif /* CHARM_AVATAR_H */
