#include "charm_ui.h"
#include "../board_config.h"
#include <stddef.h>

static void emit(charm_ui_t *ui, charm_event_t evt) {
    if (ui && ui->emit_event) {
        ui->emit_event(evt, ui->emit_ctx);
    }
}

static void on_lock_ring_click(lv_event_t *e) {
    charm_ui_t *ui = (charm_ui_t *)lv_event_get_user_data(e);
    emit(ui, CHARM_EVT_UNLOCK);
}

static void on_avatar_click(lv_event_t *e) {
    charm_ui_t *ui = (charm_ui_t *)lv_event_get_user_data(e);
    emit(ui, CHARM_EVT_AVATAR_TAP);
}

static void on_talk_press(lv_event_t *e) {
    charm_ui_t *ui = (charm_ui_t *)lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        emit(ui, CHARM_EVT_PTT_START);
    } else if (code == LV_EVENT_RELEASED) {
        emit(ui, CHARM_EVT_PTT_END);
    }
}

static void on_style_click(lv_event_t *e) {
    charm_ui_t *ui = (charm_ui_t *)lv_event_get_user_data(e);
    emit(ui, CHARM_EVT_CYCLE_THEME);
}

static void on_fidget_click(lv_event_t *e) {
    charm_ui_t *ui = (charm_ui_t *)lv_event_get_user_data(e);
    emit(ui, CHARM_EVT_OPEN_FIDGET);
}

static void on_fidget_exit(void *ctx) {
    charm_ui_t *ui = (charm_ui_t *)ctx;
    emit(ui, CHARM_EVT_EXIT_FIDGET);
}

static lv_obj_t *make_dock_button(lv_obj_t *parent, const char *text, int32_t w, lv_obj_t **out_lbl) {
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, 30);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(lbl);
    if (out_lbl) *out_lbl = lbl;
    return btn;
}

static void build_lock_screen(charm_ui_t *ui) {
    ui->scr_lock = lv_obj_create(NULL);
    lv_obj_remove_style_all(ui->scr_lock);
    lv_obj_set_size(ui->scr_lock, CHARM_DISP_HOR_RES, CHARM_DISP_VER_RES);
    lv_obj_set_style_bg_opa(ui->scr_lock, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ui->scr_lock, LV_OBJ_FLAG_SCROLLABLE);

    const bool has_notch = (CHARM_DISP_HAS_NOTCH != 0);

    ui->lock_brand_lbl = lv_label_create(ui->scr_lock);
    lv_label_set_text(ui->lock_brand_lbl, "MUSE CHARM");
    lv_obj_set_style_text_font(ui->lock_brand_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_letter_space(ui->lock_brand_lbl, 2, 0);
    lv_obj_align(ui->lock_brand_lbl, LV_ALIGN_TOP_MID, 0, has_notch ? 34 : 26);

    ui->lock_time_lbl = lv_label_create(ui->scr_lock);
    lv_label_set_text(ui->lock_time_lbl, "14:49");
    lv_obj_set_style_text_font(ui->lock_time_lbl, &lv_font_montserrat_28, 0);
    lv_obj_align(ui->lock_time_lbl, LV_ALIGN_TOP_MID, 0, has_notch ? 52 : 48);

    /* Biometric fingerprint progress ring */
    int32_t ring_y = has_notch ? 20 : 14;
    ui->lock_arc = lv_arc_create(ui->scr_lock);
    lv_obj_set_size(ui->lock_arc, has_notch ? 96 : 102, has_notch ? 96 : 102);
    lv_obj_align(ui->lock_arc, LV_ALIGN_CENTER, 0, ring_y);
    lv_arc_set_rotation(ui->lock_arc, 270);
    lv_arc_set_bg_angles(ui->lock_arc, 0, 360);
    lv_arc_set_range(ui->lock_arc, 0, 100);
    lv_arc_set_value(ui->lock_arc, 0);
    lv_obj_remove_style(ui->lock_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(ui->lock_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(ui->lock_arc, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ui->lock_arc, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(ui->lock_arc, true, LV_PART_INDICATOR);

    ui->lock_fp_btn = lv_button_create(ui->scr_lock);
    lv_obj_set_size(ui->lock_fp_btn, has_notch ? 72 : 76, has_notch ? 72 : 76);
    lv_obj_align(ui->lock_fp_btn, LV_ALIGN_CENTER, 0, ring_y);
    lv_obj_set_style_radius(ui->lock_fp_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ui->lock_fp_btn, 1, 0);
    lv_obj_set_style_shadow_width(ui->lock_fp_btn, 0, 0);
    lv_obj_add_event_cb(ui->lock_fp_btn, on_lock_ring_click, LV_EVENT_CLICKED, ui);

    /* Stylized fingerprint concentric rings inside button */
    lv_obj_t *r1 = lv_obj_create(ui->lock_fp_btn);
    lv_obj_remove_style_all(r1);
    lv_obj_set_size(r1, 44, 44);
    lv_obj_center(r1);
    lv_obj_set_style_radius(r1, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(r1, 2, 0);
    lv_obj_set_style_border_color(r1, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(r1, LV_OPA_30, 0);
    lv_obj_remove_flag(r1, LV_OBJ_FLAG_CLICKABLE);

    ui->lock_fp_core = lv_obj_create(ui->lock_fp_btn);
    lv_obj_remove_style_all(ui->lock_fp_core);
    lv_obj_set_size(ui->lock_fp_core, 24, 30);
    lv_obj_center(ui->lock_fp_core);
    lv_obj_set_style_radius(ui->lock_fp_core, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ui->lock_fp_core, 2, 0);
    lv_obj_set_style_border_opa(ui->lock_fp_core, LV_OPA_90, 0);
    lv_obj_remove_flag(ui->lock_fp_core, LV_OBJ_FLAG_CLICKABLE);

    ui->lock_hint_lbl = lv_label_create(ui->scr_lock);
    lv_label_set_text(ui->lock_hint_lbl, "Hold side button or tap");
    lv_obj_set_style_text_font(ui->lock_hint_lbl, &lv_font_montserrat_12, 0);
    lv_obj_align(ui->lock_hint_lbl, LV_ALIGN_BOTTOM_MID, 0, -24);
}

static void build_main_screen(charm_ui_t *ui) {
    ui->scr_main = lv_obj_create(NULL);
    lv_obj_remove_style_all(ui->scr_main);
    lv_obj_set_size(ui->scr_main, CHARM_DISP_HOR_RES, CHARM_DISP_VER_RES);
    lv_obj_set_style_bg_opa(ui->scr_main, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ui->scr_main, LV_OBJ_FLAG_SCROLLABLE);

    const bool landscape = (CHARM_DISP_HOR_RES > CHARM_DISP_VER_RES);
    const bool has_notch = (CHARM_DISP_HAS_NOTCH != 0);
    const int32_t inset_x = has_notch ? 48 : (landscape ? 16 : 24);

    /* OLED Status Bar (flanks camera notch when CHARM_DISP_HAS_NOTCH is enabled) */
    ui->status_sig_lbl = lv_label_create(ui->scr_main);
    lv_label_set_text(ui->status_sig_lbl, "5G");
    lv_obj_set_style_text_font(ui->status_sig_lbl, &lv_font_montserrat_12, 0);
    lv_obj_align(ui->status_sig_lbl, LV_ALIGN_TOP_LEFT, inset_x, has_notch ? 14 : 12);

    /* Center state pill (tucked cleanly below the top camera notch on Muse Charm shell) */
    lv_obj_t *pill = lv_obj_create(ui->scr_main);
    lv_obj_remove_style_all(pill);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, 20);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(pill, 5, 0);
    lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, has_notch ? 28 : 10);

    ui->status_state_dot = lv_obj_create(pill);
    lv_obj_remove_style_all(ui->status_state_dot);
    lv_obj_set_size(ui->status_state_dot, 7, 7);
    lv_obj_set_style_radius(ui->status_state_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ui->status_state_dot, LV_OPA_COVER, 0);

    ui->status_state_lbl = lv_label_create(pill);
    lv_label_set_text(ui->status_state_lbl, "READY");
    lv_obj_set_style_text_font(ui->status_state_lbl, &lv_font_montserrat_12, 0);

    ui->status_batt_lbl = lv_label_create(ui->scr_main);
    lv_label_set_text(ui->status_batt_lbl, "88%");
    lv_obj_set_style_text_font(ui->status_batt_lbl, &lv_font_montserrat_12, 0);
    lv_obj_align(ui->status_batt_lbl, LV_ALIGN_TOP_RIGHT, -inset_x, has_notch ? 14 : 12);

    /* Animated Muse Avatar Stage */
    int32_t stage_sz = has_notch ? 132 : (landscape ? 132 : 148);
    charm_avatar_create(&ui->avatar, ui->scr_main, stage_sz);
    lv_obj_align(ui->avatar.stage, LV_ALIGN_CENTER, 0, has_notch ? -14 : (landscape ? -18 : -24));
    lv_obj_add_event_cb(ui->avatar.stage, on_avatar_click, LV_EVENT_CLICKED, ui);

    /* Caption / Live Transcript Card */
    int32_t card_w = has_notch ? (CHARM_DISP_HOR_RES - 54) : (CHARM_DISP_HOR_RES - 28);
    ui->caption_card = lv_obj_create(ui->scr_main);
    lv_obj_remove_style_all(ui->caption_card);
    lv_obj_set_size(ui->caption_card, card_w, (landscape || has_notch) ? 36 : 44);
    lv_obj_align(ui->caption_card, LV_ALIGN_BOTTOM_MID, 0, has_notch ? -58 : (landscape ? -46 : -56));
    lv_obj_set_style_radius(ui->caption_card, 14, 0);
    lv_obj_set_style_bg_opa(ui->caption_card, LV_OPA_70, 0);
    lv_obj_set_style_border_width(ui->caption_card, 1, 0);
    lv_obj_set_style_border_opa(ui->caption_card, LV_OPA_30, 0);
    lv_obj_set_style_pad_hor(ui->caption_card, 10, 0);
    lv_obj_set_style_pad_ver(ui->caption_card, 4, 0);
    lv_obj_remove_flag(ui->caption_card, LV_OBJ_FLAG_SCROLLABLE);

    ui->caption_lbl = lv_label_create(ui->caption_card);
    lv_obj_set_width(ui->caption_lbl, card_w - 20);
    lv_label_set_long_mode(ui->caption_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ui->caption_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ui->caption_lbl, &lv_font_montserrat_12, 0);
    lv_label_set_text(ui->caption_lbl, "Hold Talk or side button");
    lv_obj_center(ui->caption_lbl);

    /* Bottom Dock (inset inside squircle corners when CHARM_DISP_HAS_NOTCH) */
    int32_t dock_w = has_notch ? (CHARM_DISP_HOR_RES - 72) : (CHARM_DISP_HOR_RES - 36);
    ui->dock = lv_obj_create(ui->scr_main);
    lv_obj_remove_style_all(ui->dock);
    lv_obj_set_size(ui->dock, dock_w, 32);
    lv_obj_align(ui->dock, LV_ALIGN_BOTTOM_MID, 0, has_notch ? -20 : -14);
    lv_obj_set_flex_flow(ui->dock, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->dock, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(ui->dock, LV_OBJ_FLAG_SCROLLABLE);

    int32_t btn_w = (dock_w - 14) / 3;
    ui->btn_talk   = make_dock_button(ui->dock, "Talk",   btn_w, &ui->btn_talk_lbl);
    ui->btn_style  = make_dock_button(ui->dock, "Style",  btn_w, NULL);
    ui->btn_fidget = make_dock_button(ui->dock, "Fidget", btn_w, NULL);

    lv_obj_add_event_cb(ui->btn_talk, on_talk_press, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(ui->btn_talk, on_talk_press, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(ui->btn_style, on_style_click, LV_EVENT_CLICKED, ui);
    lv_obj_add_event_cb(ui->btn_fidget, on_fidget_click, LV_EVENT_CLICKED, ui);
}

static void apply_ui_theme(charm_ui_t *ui, charm_theme_id_t theme_id) {
    const charm_theme_palette_t *p = charm_theme_get(theme_id);
    lv_color_t c_bg   = lv_color_hex(p->bg_hex);
    lv_color_t c_surf = lv_color_hex(p->surface_hex);
    lv_color_t c_prim = lv_color_hex(p->primary_hex);
    lv_color_t c_txt  = lv_color_hex(p->text_hex);
    lv_color_t c_mut  = lv_color_hex(p->muted_hex);

    /* Lock screen */
    lv_obj_set_style_bg_color(ui->scr_lock, c_bg, 0);
    lv_obj_set_style_text_color(ui->lock_brand_lbl, c_prim, 0);
    lv_obj_set_style_text_color(ui->lock_time_lbl, c_txt, 0);
    lv_obj_set_style_text_color(ui->lock_hint_lbl, c_mut, 0);
    lv_obj_set_style_arc_color(ui->lock_arc, c_surf, LV_PART_MAIN);
    lv_obj_set_style_arc_color(ui->lock_arc, c_prim, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(ui->lock_fp_btn, c_surf, 0);
    lv_obj_set_style_border_color(ui->lock_fp_btn, c_prim, 0);
    lv_obj_set_style_border_color(ui->lock_fp_core, c_prim, 0);

    /* Main screen */
    lv_obj_set_style_bg_color(ui->scr_main, c_bg, 0);
    lv_obj_set_style_text_color(ui->status_sig_lbl, c_mut, 0);
    lv_obj_set_style_text_color(ui->status_state_lbl, c_txt, 0);
    lv_obj_set_style_text_color(ui->status_batt_lbl, c_mut, 0);

    lv_obj_set_style_bg_color(ui->caption_card, c_surf, 0);
    lv_obj_set_style_border_color(ui->caption_card, c_prim, 0);
    lv_obj_set_style_text_color(ui->caption_lbl, c_txt, 0);

    lv_obj_t *btns[3] = { ui->btn_talk, ui->btn_style, ui->btn_fidget };
    for (int i = 0; i < 3; i++) {
        lv_obj_set_style_bg_color(btns[i], c_surf, 0);
        lv_obj_set_style_border_color(btns[i], (i == 0) ? c_prim : c_mut, 0);
        lv_obj_set_style_border_opa(btns[i], (i == 0) ? LV_OPA_80 : LV_OPA_40, 0);
        lv_obj_set_style_text_color(btns[i], c_txt, 0);
    }

    ui->applied_theme = theme_id;
    ui->theme_initialized = true;
}

void charm_ui_init(charm_ui_t *ui,
                   const charm_hal_t *hal,
                   charm_ui_event_cb_t emit_event,
                   void *emit_ctx) {
    if (!ui) return;
    *ui = (charm_ui_t){0};
    ui->hal = hal;
    ui->emit_event = emit_event;
    ui->emit_ctx = emit_ctx;

    build_lock_screen(ui);
    build_main_screen(ui);
    charm_fidget_create(&ui->fidget, hal, on_fidget_exit, ui);

    apply_ui_theme(ui, CHARM_THEME_AURORA);

    ui->loaded_screen_state = CHARM_STATE_LOCKED;
    lv_screen_load(ui->scr_lock);
}

static lv_obj_t *screen_for_state(charm_ui_t *ui, charm_state_t s) {
    if (s == CHARM_STATE_LOCKED) return ui->scr_lock;
    if (s == CHARM_STATE_FIDGET) return ui->fidget.screen;
    return ui->scr_main;
}

void charm_ui_sync(charm_ui_t *ui,
                   const charm_model_t *m,
                   const charm_touch_state_t *touch) {
    if (!ui || !m) return;

    if (!ui->theme_initialized || ui->applied_theme != m->theme) {
        apply_ui_theme(ui, m->theme);
    }

    /* Switch active LVGL screen when crossing Lock / Main / Fidget boundaries */
    lv_obj_t *want_scr = screen_for_state(ui, m->state);
    lv_obj_t *cur_scr  = screen_for_state(ui, ui->loaded_screen_state);
    if (want_scr != cur_scr) {
        lv_screen_load_anim(want_scr, LV_SCR_LOAD_ANIM_FADE_IN, 160, 0, false);
        ui->loaded_screen_state = m->state;
    }

    if (m->state == CHARM_STATE_LOCKED) {
        lv_arc_set_value(ui->lock_arc, m->unlock_progress);
        /* Gentle clock increment based on uptime minutes */
        uint32_t mins = (14 * 60 + 49 + (m->now_ms / 60000)) % (24 * 60);
        char tbuf[16];
        lv_snprintf(tbuf, sizeof(tbuf), "%02lu:%02lu", (unsigned long)(mins / 60), (unsigned long)(mins % 60));
        lv_label_set_text(ui->lock_time_lbl, tbuf);
        return;
    }

    if (m->state == CHARM_STATE_FIDGET) {
        charm_fidget_update(&ui->fidget, m);
        return;
    }

    /* Main Screen Updates */
    const charm_theme_palette_t *p = charm_theme_get(m->theme);

    /* Status bar */
    lv_label_set_text(ui->status_sig_lbl, m->power.wifi_connected ? "5G" : "OFF");
    char bbuf[16];
    lv_snprintf(bbuf, sizeof(bbuf), "%s%u%%", m->power.charging ? "+" : "", (unsigned)m->power.battery_pct);
    lv_label_set_text(ui->status_batt_lbl, bbuf);
    lv_obj_set_style_text_color(ui->status_batt_lbl,
                                m->power.charging ? lv_color_hex(0x34D399) : lv_color_hex(p->muted_hex),
                                0);

    lv_label_set_text(ui->status_state_lbl, charm_state_name(m->state));
    lv_color_t dot_c = lv_color_hex(p->primary_hex);
    if (m->state == CHARM_STATE_LISTENING)     dot_c = lv_color_hex(0xFB7185);
    else if (m->state == CHARM_STATE_THINKING) dot_c = lv_color_hex(0xFBBF24);
    else if (m->state == CHARM_STATE_SPEAKING) dot_c = lv_color_hex(0x34D399);
    lv_obj_set_style_bg_color(ui->status_state_dot, dot_c, 0);

    /* Highlight Talk button when listening */
    if (m->state == CHARM_STATE_LISTENING) {
        lv_obj_set_style_bg_color(ui->btn_talk, lv_color_hex(0xFB7185), 0);
        lv_label_set_text(ui->btn_talk_lbl, "Send");
    } else {
        lv_obj_set_style_bg_color(ui->btn_talk, lv_color_hex(p->surface_hex), 0);
        lv_label_set_text(ui->btn_talk_lbl, "Talk");
    }

    /* Caption text */
    if (m->caption_body) {
        lv_label_set_text(ui->caption_lbl, m->caption_body);
    }

    /* Avatar gaze tracks touch position on the OLED */
    if (touch && touch->pressed) {
        int16_t cx = CHARM_DISP_HOR_RES / 2;
        int16_t cy = (CHARM_DISP_VER_RES / 2) - 24;
        charm_avatar_set_gaze_target(&ui->avatar, (int16_t)((touch->x - cx) / 10), (int16_t)((touch->y - cy) / 12));
    } else {
        charm_avatar_set_gaze_target(&ui->avatar, 0, 0);
    }

    charm_avatar_update(&ui->avatar, m);
}
