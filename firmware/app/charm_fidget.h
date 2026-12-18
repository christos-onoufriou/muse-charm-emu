#ifndef CHARM_FIDGET_H
#define CHARM_FIDGET_H

#include "lvgl.h"
#include "charm_state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CHARM_FIDGET_ORB_COUNT 7

typedef struct {
    lv_obj_t *btn;
    lv_obj_t *ring;
    int16_t   base_x;
    int16_t   base_y;
    uint8_t   radius;
    uint8_t   color_idx;
    uint32_t  pop_until_ms;
    uint32_t  phase_offset;
} charm_fidget_orb_t;

typedef struct {
    lv_obj_t          *screen;
    lv_obj_t          *score_lbl;
    lv_obj_t          *combo_lbl;
    lv_obj_t          *back_btn;
    lv_obj_t          *playfield;
    charm_fidget_orb_t orbs[CHARM_FIDGET_ORB_COUNT];
    uint32_t           score;
    uint32_t           combo;
    uint32_t           last_pop_ms;
    uint32_t           now_ms;
    charm_theme_id_t   applied_theme;
    bool               theme_initialized;
    const charm_hal_t *hal;
    void             (*on_exit)(void *ctx);
    void              *exit_ctx;
} charm_fidget_t;

void charm_fidget_create(charm_fidget_t *fg,
                         const charm_hal_t *hal,
                         void (*on_exit)(void *ctx),
                         void *exit_ctx);
void charm_fidget_update(charm_fidget_t *fg, const charm_model_t *m);

#ifdef __cplusplus
}
#endif

#endif /* CHARM_FIDGET_H */
