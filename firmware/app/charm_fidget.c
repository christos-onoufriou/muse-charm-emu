#include "charm_fidget.h"
#include "charm_audio.h"
#include "../board_config.h"
#include <stdio.h>

static const uint32_t k_orb_colors[6] = {
    0x38BDF8, 0x818CF8, 0xFB7185, 0x34D399, 0xFBBF24, 0xE879F9
};

static int32_t tri_wave_f(uint32_t now_ms, uint32_t period_ms, int32_t amp) {
    if (period_ms == 0) return 0;
    uint32_t half = period_ms / 2;
    uint32_t pos = now_ms % period_ms;
    int32_t  val = (pos < half) ? (int32_t)pos : (int32_t)(period_ms - pos);
    return ((val * 2 * amp) / (int32_t)half) - amp;
}

static void update_score_labels(charm_fidget_t *fg) {
    char buf[32];
    lv_snprintf(buf, sizeof(buf), "POP %lu", (unsigned long)fg->score);
    lv_label_set_text(fg->score_lbl, buf);

    if (fg->combo > 1) {
        lv_snprintf(buf, sizeof(buf), "x%lu COMBO", (unsigned long)fg->combo);
        lv_label_set_text(fg->combo_lbl, buf);
        lv_obj_remove_flag(fg->combo_lbl, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(fg->combo_lbl, LV_OBJ_FLAG_HIDDEN);
    }
}

static void pop_orb(charm_fidget_t *fg, int idx) {
    if (idx < 0 || idx >= CHARM_FIDGET_ORB_COUNT) return;
    charm_fidget_orb_t *orb = &fg->orbs[idx];
    if (fg->now_ms < orb->pop_until_ms) return;

    orb->pop_until_ms = fg->now_ms + 320;
    orb->color_idx = (uint8_t)((orb->color_idx + 1 + (fg->score % 3)) % 6);

    if (fg->now_ms - fg->last_pop_ms < 1400) {
        fg->combo++;
    } else {
        fg->combo = 1;
    }
    fg->last_pop_ms = fg->now_ms;
    fg->score += fg->combo;
    update_score_labels(fg);

    charm_audio_play_chime(CHARM_CHIME_POP);
    if (fg->hal && fg->hal->haptic_trigger) {
        fg->hal->haptic_trigger(CHARM_HAPTIC_POP, fg->hal->user_ctx);
    }
}

static void orb_click_cb(lv_event_t *e) {
    charm_fidget_t *fg = (charm_fidget_t *)lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    for (int i = 0; i < CHARM_FIDGET_ORB_COUNT; i++) {
        if (fg->orbs[i].btn == target) {
            pop_orb(fg, i);
            break;
        }
    }
}

static void back_click_cb(lv_event_t *e) {
    charm_fidget_t *fg = (charm_fidget_t *)lv_event_get_user_data(e);
    if (fg && fg->on_exit) {
        fg->on_exit(fg->exit_ctx);
    }
}

void charm_fidget_create(charm_fidget_t *fg,
                         const charm_hal_t *hal,
                         void (*on_exit)(void *ctx),
                         void *exit_ctx) {
    if (!fg) return;
    *fg = (charm_fidget_t){0};
    fg->hal = hal;
    fg->on_exit = on_exit;
    fg->exit_ctx = exit_ctx;

    fg->screen = lv_obj_create(NULL);
    lv_obj_remove_style_all(fg->screen);
    lv_obj_set_size(fg->screen, CHARM_DISP_HOR_RES, CHARM_DISP_VER_RES);
    lv_obj_set_style_bg_opa(fg->screen, LV_OPA_COVER, 0);
    lv_obj_remove_flag(fg->screen, LV_OBJ_FLAG_SCROLLABLE);

    const bool has_notch = (CHARM_DISP_HAS_NOTCH != 0);

    /* Top bar: Back pill + Score (clears camera notch & squircle corners) */
    fg->back_btn = lv_button_create(fg->screen);
    lv_obj_set_size(fg->back_btn, 58, 28);
    lv_obj_align(fg->back_btn, LV_ALIGN_TOP_LEFT, has_notch ? 44 : 22, has_notch ? 22 : 16);
    lv_obj_set_style_radius(fg->back_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(fg->back_btn, LV_OPA_80, 0);
    lv_obj_set_style_border_width(fg->back_btn, 1, 0);
    lv_obj_set_style_shadow_width(fg->back_btn, 0, 0);
    lv_obj_add_event_cb(fg->back_btn, back_click_cb, LV_EVENT_CLICKED, fg);

    lv_obj_t *back_lbl = lv_label_create(fg->back_btn);
    lv_label_set_text(back_lbl, "< Back");
    lv_obj_set_style_text_font(back_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(back_lbl);

    fg->score_lbl = lv_label_create(fg->screen);
    lv_obj_align(fg->score_lbl, LV_ALIGN_TOP_RIGHT, has_notch ? -44 : -22, has_notch ? 28 : 22);
    lv_obj_set_style_text_font(fg->score_lbl, &lv_font_montserrat_14, 0);
    lv_label_set_text(fg->score_lbl, "POP 0");

    fg->combo_lbl = lv_label_create(fg->screen);
    lv_obj_align(fg->combo_lbl, LV_ALIGN_BOTTOM_MID, 0, has_notch ? -22 : -16);
    lv_obj_set_style_text_font(fg->combo_lbl, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(fg->combo_lbl, LV_OBJ_FLAG_HIDDEN);

    /* Playfield container */
    int32_t pf_w = CHARM_DISP_HOR_RES - (has_notch ? 64 : 28);
    int32_t pf_h = CHARM_DISP_VER_RES - (has_notch ? 104 : 86);
    fg->playfield = lv_obj_create(fg->screen);
    lv_obj_remove_style_all(fg->playfield);
    lv_obj_set_size(fg->playfield, pf_w, pf_h);
    lv_obj_align(fg->playfield, LV_ALIGN_CENTER, 0, has_notch ? 12 : 10);
    lv_obj_remove_flag(fg->playfield, LV_OBJ_FLAG_SCROLLABLE);

    /* Balanced cluster layout for both 240x280 and 320x240 */
    const int16_t rel_x[CHARM_FIDGET_ORB_COUNT] = {   0, -56,  56, -48,  48, -14,  24 };
    const int16_t rel_y[CHARM_FIDGET_ORB_COUNT] = { -58, -22, -22,  34,  34,  -2,  66 };
    const uint8_t radii[CHARM_FIDGET_ORB_COUNT] = {  22,  19,  19,  21,  18,  24,  17 };

    for (int i = 0; i < CHARM_FIDGET_ORB_COUNT; i++) {
        charm_fidget_orb_t *orb = &fg->orbs[i];
        orb->base_x = (int16_t)((rel_x[i] * pf_w) / 212);
        orb->base_y = (int16_t)((rel_y[i] * pf_h) / 194);
        orb->radius = radii[i];
        orb->color_idx = (uint8_t)(i % 6);
        orb->phase_offset = (uint32_t)(i * 410);

        /* Expanding pop ring behind the orb */
        orb->ring = lv_obj_create(fg->playfield);
        lv_obj_remove_style_all(orb->ring);
        lv_obj_set_style_radius(orb->ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(orb->ring, 2, 0);
        lv_obj_set_style_border_opa(orb->ring, LV_OPA_0, 0);
        lv_obj_remove_flag(orb->ring, LV_OBJ_FLAG_CLICKABLE);

        /* Tactile orb button */
        orb->btn = lv_obj_create(fg->playfield);
        lv_obj_remove_style_all(orb->btn);
        lv_obj_set_size(orb->btn, orb->radius * 2, orb->radius * 2);
        lv_obj_set_style_radius(orb->btn, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(orb->btn, LV_OPA_90, 0);
        lv_obj_set_style_border_width(orb->btn, 2, 0);
        lv_obj_set_style_border_color(orb->btn, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(orb->btn, LV_OPA_40, 0);
        lv_obj_add_flag(orb->btn, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(orb->btn, orb_click_cb, LV_EVENT_PRESSED, fg);

        /* Small gloss highlight inside each orb */
        lv_obj_t *dot = lv_obj_create(orb->btn);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 8, 5);
        lv_obj_align(dot, LV_ALIGN_TOP_LEFT, 7, 5);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_50, 0);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
    }

    update_score_labels(fg);
}

void charm_fidget_update(charm_fidget_t *fg, const charm_model_t *m) {
    if (!fg || !m) return;
    fg->now_ms = m->now_ms;

    if (!fg->theme_initialized || fg->applied_theme != m->theme) {
        const charm_theme_palette_t *p = charm_theme_get(m->theme);
        lv_obj_set_style_bg_color(fg->screen, lv_color_hex(p->bg_hex), 0);
        lv_obj_set_style_bg_color(fg->back_btn, lv_color_hex(p->surface_hex), 0);
        lv_obj_set_style_border_color(fg->back_btn, lv_color_hex(p->primary_hex), 0);
        lv_obj_set_style_text_color(fg->back_btn, lv_color_hex(p->text_hex), 0);
        lv_obj_set_style_text_color(fg->score_lbl, lv_color_hex(p->primary_hex), 0);
        lv_obj_set_style_text_color(fg->combo_lbl, lv_color_hex(p->secondary_hex), 0);
        fg->applied_theme = m->theme;
        fg->theme_initialized = true;
    }

    /* Reset combo label if idle > 1.8s */
    if (fg->combo > 1 && (m->now_ms - fg->last_pop_ms > 1800)) {
        fg->combo = 0;
        update_score_labels(fg);
    }

    for (int i = 0; i < CHARM_FIDGET_ORB_COUNT; i++) {
        charm_fidget_orb_t *orb = &fg->orbs[i];
        int32_t dx = tri_wave_f(m->now_ms + orb->phase_offset, 2600 + (uint32_t)(i * 190), 5);
        int32_t dy = tri_wave_f(m->now_ms + orb->phase_offset + 500, 2100 + (uint32_t)(i * 150), 6);

        lv_color_t col = lv_color_hex(k_orb_colors[orb->color_idx]);
        lv_obj_set_style_bg_color(orb->btn, col, 0);
        lv_obj_set_style_border_color(orb->ring, col, 0);

        if (m->now_ms < orb->pop_until_ms) {
            uint32_t rem = orb->pop_until_ms - m->now_ms;
            uint32_t prog = 320 - rem; /* 0..320 */
            int32_t ring_sz = (orb->radius * 2) + (int32_t)((prog * 34) / 320);
            lv_opa_t ring_opa = (lv_opa_t)(220 - (prog * 220) / 320);

            lv_obj_set_size(orb->ring, ring_sz, ring_sz);
            lv_obj_align(orb->ring, LV_ALIGN_CENTER, orb->base_x + dx, orb->base_y + dy);
            lv_obj_set_style_border_opa(orb->ring, ring_opa, 0);

            /* Shrink then spring back */
            int32_t cur_d = (prog < 120)
                ? (int32_t)(orb->radius * 2 - (prog * orb->radius) / 120)
                : (int32_t)(orb->radius + ((prog - 120) * orb->radius) / 200);
            if (cur_d < 8) cur_d = 8;
            lv_obj_set_size(orb->btn, cur_d, cur_d);
            lv_obj_align(orb->btn, LV_ALIGN_CENTER, orb->base_x + dx, orb->base_y + dy);
        } else {
            lv_obj_set_style_border_opa(orb->ring, LV_OPA_0, 0);
            int32_t breath = tri_wave_f(m->now_ms + orb->phase_offset, 1800, 2);
            int32_t cur_d = (orb->radius * 2) + breath;
            lv_obj_set_size(orb->btn, cur_d, cur_d);
            lv_obj_align(orb->btn, LV_ALIGN_CENTER, orb->base_x + dx, orb->base_y + dy);
        }
    }
}
