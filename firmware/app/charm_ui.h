#ifndef CHARM_UI_H
#define CHARM_UI_H

#include "lvgl.h"
#include "charm_state.h"
#include "charm_avatar.h"
#include "charm_fidget.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*charm_ui_event_cb_t)(charm_event_t evt, void *ctx);

typedef struct {
    /* Screens */
    lv_obj_t *scr_lock;
    lv_obj_t *scr_main;

    /* Lock screen widgets */
    lv_obj_t *lock_time_lbl;
    lv_obj_t *lock_brand_lbl;
    lv_obj_t *lock_arc;
    lv_obj_t *lock_fp_btn;
    lv_obj_t *lock_fp_core;
    lv_obj_t *lock_hint_lbl;

    /* Main screen status bar */
    lv_obj_t *status_sig_lbl;
    lv_obj_t *status_state_dot;
    lv_obj_t *status_state_lbl;
    lv_obj_t *status_batt_lbl;

    /* Main screen center & caption */
    charm_avatar_t avatar;
    lv_obj_t *caption_card;
    lv_obj_t *caption_lbl;

    /* Main screen bottom dock */
    lv_obj_t *dock;
    lv_obj_t *btn_talk;
    lv_obj_t *btn_talk_lbl;
    lv_obj_t *btn_style;
    lv_obj_t *btn_fidget;

    /* Fidget game screen */
    charm_fidget_t fidget;

    /* Active tracking */
    charm_state_t    loaded_screen_state;
    charm_theme_id_t applied_theme;
    bool             theme_initialized;

    charm_ui_event_cb_t emit_event;
    void               *emit_ctx;
    const charm_hal_t  *hal;
} charm_ui_t;

void charm_ui_init(charm_ui_t *ui,
                   const charm_hal_t *hal,
                   charm_ui_event_cb_t emit_event,
                   void *emit_ctx);

void charm_ui_sync(charm_ui_t *ui,
                   const charm_model_t *m,
                   const charm_touch_state_t *touch);

#ifdef __cplusplus
}
#endif

#endif /* CHARM_UI_H */
