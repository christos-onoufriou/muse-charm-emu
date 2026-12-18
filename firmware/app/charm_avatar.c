#include "charm_avatar.h"
#include <stddef.h>

/* Integer triangle wave in [-amp, +amp] with period `period_ms` */
static int32_t tri_wave(uint32_t now_ms, uint32_t period_ms, int32_t amp) {
    if (period_ms == 0) return 0;
    uint32_t half = period_ms / 2;
    uint32_t pos = now_ms % period_ms;
    int32_t  val = (pos < half) ? (int32_t)pos : (int32_t)(period_ms - pos);
    /* val in [0, half] -> [-amp, +amp] */
    return ((val * 2 * amp) / (int32_t)half) - amp;
}

static void strip_obj(lv_obj_t *obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
}

static void apply_theme(charm_avatar_t *av, charm_theme_id_t theme_id) {
    const charm_theme_palette_t *p = charm_theme_get(theme_id);
    lv_color_t c_prim = lv_color_hex(p->primary_hex);
    lv_color_t c_sec  = lv_color_hex(p->secondary_hex);
    lv_color_t c_surf = lv_color_hex(p->surface_hex);
    lv_color_t c_eye  = lv_color_hex(p->eye_hex);

    lv_obj_set_style_border_color(av->pulse_ring, c_prim, 0);
    lv_obj_set_style_bg_color(av->aura_ring, c_prim, 0);
    lv_obj_set_style_border_color(av->aura_ring, c_sec, 0);

    lv_obj_set_style_arc_color(av->orbit_arc, c_prim, LV_PART_INDICATOR);

    lv_obj_set_style_bg_color(av->body, c_surf, 0);
    lv_obj_set_style_bg_grad_color(av->body, lv_color_mix(c_sec, c_surf, 70), 0);
    lv_obj_set_style_border_color(av->body, c_prim, 0);

    lv_obj_set_style_bg_color(av->eye_l, c_eye, 0);
    lv_obj_set_style_bg_color(av->eye_r, c_eye, 0);

    lv_obj_set_style_bg_color(av->blush_l, c_prim, 0);
    lv_obj_set_style_bg_color(av->blush_r, c_prim, 0);

    for (int i = 0; i < 5; i++) {
        lv_color_t bar_c = (i % 2 == 0) ? c_prim : c_sec;
        lv_obj_set_style_bg_color(av->eq_bars[i], bar_c, 0);
    }

    /* Outfit / personality accent varies per theme */
    lv_obj_set_style_bg_color(av->accessory_l, c_prim, 0);
    lv_obj_set_style_bg_color(av->accessory_r, c_sec, 0);

    switch (theme_id) {
        case CHARM_THEME_AURORA:
            /* Floating halo pearl */
            lv_obj_set_size(av->accessory_l, 22, 5);
            lv_obj_align(av->accessory_l, LV_ALIGN_TOP_MID, 0, 8);
            lv_obj_set_style_radius(av->accessory_l, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(av->accessory_l, LV_OPA_80, 0);
            lv_obj_add_flag(av->accessory_r, LV_OBJ_FLAG_HIDDEN);
            break;

        case CHARM_THEME_SOLARIS:
            /* Twin sun-crest pips */
            lv_obj_set_size(av->accessory_l, 10, 10);
            lv_obj_align(av->accessory_l, LV_ALIGN_TOP_MID, -14, 7);
            lv_obj_set_style_radius(av->accessory_l, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(av->accessory_l, LV_OPA_90, 0);

            lv_obj_remove_flag(av->accessory_r, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_size(av->accessory_r, 10, 10);
            lv_obj_align(av->accessory_r, LV_ALIGN_TOP_MID, 14, 7);
            lv_obj_set_style_radius(av->accessory_r, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(av->accessory_r, LV_OPA_90, 0);
            break;

        case CHARM_THEME_EMERALD:
            /* Cute cat/sprout ear buds */
            lv_obj_set_size(av->accessory_l, 14, 7);
            lv_obj_align(av->accessory_l, LV_ALIGN_TOP_MID, -22, 10);
            lv_obj_set_style_radius(av->accessory_l, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(av->accessory_l, LV_OPA_90, 0);

            lv_obj_remove_flag(av->accessory_r, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_size(av->accessory_r, 14, 7);
            lv_obj_align(av->accessory_r, LV_ALIGN_TOP_MID, 22, 10);
            lv_obj_set_style_radius(av->accessory_r, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(av->accessory_r, LV_OPA_90, 0);
            break;

        case CHARM_THEME_CYBER:
        default:
            /* Sleek cyber brow visor */
            lv_obj_set_size(av->accessory_l, 52, 4);
            lv_obj_align(av->accessory_l, LV_ALIGN_TOP_MID, 0, 18);
            lv_obj_set_style_radius(av->accessory_l, 2, 0);
            lv_obj_set_style_bg_opa(av->accessory_l, LV_OPA_90, 0);
            lv_obj_add_flag(av->accessory_r, LV_OBJ_FLAG_HIDDEN);
            break;
    }

    av->applied_theme = theme_id;
    av->theme_initialized = true;
}

void charm_avatar_create(charm_avatar_t *av, lv_obj_t *parent, int32_t stage_size) {
    if (!av || !parent) return;
    *av = (charm_avatar_t){0};
    av->stage_size = stage_size;

    av->stage = lv_obj_create(parent);
    strip_obj(av->stage);
    lv_obj_set_size(av->stage, stage_size, stage_size);
    lv_obj_add_flag(av->stage, LV_OBJ_FLAG_CLICKABLE);

    /* Outer pulse ring (used during LISTENING) */
    av->pulse_ring = lv_obj_create(av->stage);
    strip_obj(av->pulse_ring);
    lv_obj_set_size(av->pulse_ring, stage_size - 6, stage_size - 6);
    lv_obj_center(av->pulse_ring);
    lv_obj_set_style_radius(av->pulse_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(av->pulse_ring, 2, 0);
    lv_obj_set_style_border_opa(av->pulse_ring, LV_OPA_0, 0);

    /* Soft ambient glow halo */
    int32_t aura_sz = (stage_size * 82) / 100;
    av->aura_ring = lv_obj_create(av->stage);
    strip_obj(av->aura_ring);
    lv_obj_set_size(av->aura_ring, aura_sz, aura_sz);
    lv_obj_center(av->aura_ring);
    lv_obj_set_style_radius(av->aura_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(av->aura_ring, LV_OPA_20, 0);
    lv_obj_set_style_border_width(av->aura_ring, 2, 0);
    lv_obj_set_style_border_opa(av->aura_ring, LV_OPA_30, 0);

    /* Orbit spinner arc (visible in THINKING) */
    av->orbit_arc = lv_arc_create(av->stage);
    lv_obj_set_size(av->orbit_arc, aura_sz + 10, aura_sz + 10);
    lv_obj_center(av->orbit_arc);
    lv_arc_set_bg_angles(av->orbit_arc, 0, 360);
    lv_arc_set_angles(av->orbit_arc, 0, 95);
    lv_obj_remove_style(av->orbit_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(av->orbit_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(av->orbit_arc, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(av->orbit_arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(av->orbit_arc, LV_OPA_0, LV_PART_MAIN);
    lv_obj_add_flag(av->orbit_arc, LV_OBJ_FLAG_HIDDEN);

    /* Core Avatar Body Orb */
    int32_t body_sz = (stage_size * 68) / 100;
    av->body = lv_obj_create(av->stage);
    strip_obj(av->body);
    lv_obj_set_size(av->body, body_sz, body_sz);
    lv_obj_center(av->body);
    lv_obj_set_style_radius(av->body, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(av->body, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_grad_dir(av->body, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_width(av->body, 2, 0);
    lv_obj_set_style_border_opa(av->body, LV_OPA_80, 0);

    /* Subtle top glass sheen */
    av->sheen = lv_obj_create(av->body);
    strip_obj(av->sheen);
    lv_obj_set_size(av->sheen, (body_sz * 54) / 100, 10);
    lv_obj_align(av->sheen, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_set_style_radius(av->sheen, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(av->sheen, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(av->sheen, LV_OPA_10, 0);

    /* Theme accessories */
    av->accessory_l = lv_obj_create(av->body);
    strip_obj(av->accessory_l);
    av->accessory_r = lv_obj_create(av->body);
    strip_obj(av->accessory_r);

    /* Expressive OLED Eyes */
    av->eye_l = lv_obj_create(av->body);
    strip_obj(av->eye_l);
    lv_obj_set_size(av->eye_l, 15, 22);
    lv_obj_set_style_radius(av->eye_l, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(av->eye_l, LV_OPA_COVER, 0);

    av->eye_r = lv_obj_create(av->body);
    strip_obj(av->eye_r);
    lv_obj_set_size(av->eye_r, 15, 22);
    lv_obj_set_style_radius(av->eye_r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(av->eye_r, LV_OPA_COVER, 0);

    /* Specular eye glints */
    av->glint_l = lv_obj_create(av->eye_l);
    strip_obj(av->glint_l);
    lv_obj_set_size(av->glint_l, 5, 5);
    lv_obj_align(av->glint_l, LV_ALIGN_TOP_LEFT, 3, 3);
    lv_obj_set_style_radius(av->glint_l, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(av->glint_l, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(av->glint_l, LV_OPA_90, 0);

    av->glint_r = lv_obj_create(av->eye_r);
    strip_obj(av->glint_r);
    lv_obj_set_size(av->glint_r, 5, 5);
    lv_obj_align(av->glint_r, LV_ALIGN_TOP_LEFT, 3, 3);
    lv_obj_set_style_radius(av->glint_r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(av->glint_r, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(av->glint_r, LV_OPA_90, 0);

    /* Subtle blush cheeks (glow when happy/tapped) */
    av->blush_l = lv_obj_create(av->body);
    strip_obj(av->blush_l);
    lv_obj_set_size(av->blush_l, 12, 6);
    lv_obj_set_style_radius(av->blush_l, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(av->blush_l, LV_OPA_0, 0);

    av->blush_r = lv_obj_create(av->body);
    strip_obj(av->blush_r);
    lv_obj_set_size(av->blush_r, 12, 6);
    lv_obj_set_style_radius(av->blush_r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(av->blush_r, LV_OPA_0, 0);

    /* 5-bar voice equalizer / mouth strip */
    for (int i = 0; i < 5; i++) {
        av->eq_bars[i] = lv_obj_create(av->body);
        strip_obj(av->eq_bars[i]);
        lv_obj_set_size(av->eq_bars[i], 5, 5);
        lv_obj_set_style_radius(av->eq_bars[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(av->eq_bars[i], LV_OPA_COVER, 0);
    }

    av->next_blink_ms = 2400;
    apply_theme(av, CHARM_THEME_AURORA);
}

void charm_avatar_set_gaze_target(charm_avatar_t *av, int16_t dx_px, int16_t dy_px) {
    if (!av) return;
    if (dx_px < -10) dx_px = -10;
    if (dx_px >  10) dx_px =  10;
    if (dy_px <  -7) dy_px =  -7;
    if (dy_px >   7) dy_px =   7;
    av->target_gaze_x = dx_px;
    av->target_gaze_y = dy_px;
}

void charm_avatar_update(charm_avatar_t *av, const charm_model_t *m) {
    if (!av || !m) return;

    if (!av->theme_initialized || av->applied_theme != m->theme) {
        apply_theme(av, m->theme);
    }

    uint32_t now = m->now_ms;
    bool is_happy = (now < m->happy_until_ms);

    /* 1. Breathing float motion on the body */
    int32_t float_y = tri_wave(now, 3200, 4);
    if (m->state == CHARM_STATE_LISTENING) {
        float_y = tri_wave(now, 1200, 3);
    } else if (is_happy) {
        float_y = tri_wave(now, 460, 5);
    }
    lv_obj_align(av->body, LV_ALIGN_CENTER, 0, float_y);

    /* 2. Aura & Pulse Ring & Orbit Arc */
    int32_t stage_sz = av->stage_size;
    int32_t base_aura = (stage_sz * 80) / 100;

    if (m->state == CHARM_STATE_LISTENING) {
        int32_t boost = (m->audio_level * 14) / 100;
        lv_obj_set_size(av->aura_ring, base_aura + boost, base_aura + boost);
        lv_obj_align(av->aura_ring, LV_ALIGN_CENTER, 0, float_y);
        lv_obj_set_style_bg_opa(av->aura_ring, LV_OPA_30, 0);

        /* Expanding radar ripple */
        uint32_t phase = (now % 1100);
        int32_t ring_sz = base_aura + (int32_t)((phase * (uint32_t)(stage_sz - base_aura + 10)) / 1100);
        uint8_t opa = (uint8_t)(210 - (phase * 210) / 1100);
        lv_obj_set_size(av->pulse_ring, ring_sz, ring_sz);
        lv_obj_align(av->pulse_ring, LV_ALIGN_CENTER, 0, float_y);
        lv_obj_set_style_border_opa(av->pulse_ring, opa, 0);
        lv_obj_add_flag(av->orbit_arc, LV_OBJ_FLAG_HIDDEN);
    } else if (m->state == CHARM_STATE_THINKING) {
        lv_obj_set_size(av->aura_ring, base_aura + 2, base_aura + 2);
        lv_obj_align(av->aura_ring, LV_ALIGN_CENTER, 0, float_y);
        lv_obj_set_style_bg_opa(av->aura_ring, LV_OPA_20, 0);
        lv_obj_set_style_border_opa(av->pulse_ring, LV_OPA_0, 0);

        lv_obj_remove_flag(av->orbit_arc, LV_OBJ_FLAG_HIDDEN);
        lv_obj_align(av->orbit_arc, LV_ALIGN_CENTER, 0, float_y);
        uint32_t rot = (now / 4) % 360;
        lv_arc_set_rotation(av->orbit_arc, (int32_t)rot);
    } else if (m->state == CHARM_STATE_SPEAKING) {
        int32_t boost = (m->audio_level * 12) / 100;
        lv_obj_set_size(av->aura_ring, base_aura + boost, base_aura + boost);
        lv_obj_align(av->aura_ring, LV_ALIGN_CENTER, 0, float_y);
        lv_obj_set_style_bg_opa(av->aura_ring, LV_OPA_30, 0);
        lv_obj_set_style_border_opa(av->pulse_ring, LV_OPA_0, 0);
        lv_obj_add_flag(av->orbit_arc, LV_OBJ_FLAG_HIDDEN);
    } else {
        int32_t breath = tri_wave(now, 3200, 4);
        lv_obj_set_size(av->aura_ring, base_aura + breath, base_aura + breath);
        lv_obj_align(av->aura_ring, LV_ALIGN_CENTER, 0, float_y);
        lv_obj_set_style_bg_opa(av->aura_ring, LV_OPA_20, 0);
        lv_obj_set_style_border_opa(av->pulse_ring, LV_OPA_0, 0);
        lv_obj_add_flag(av->orbit_arc, LV_OBJ_FLAG_HIDDEN);
    }

    /* 3. Smooth gaze tracking + curious idle glance */
    int16_t tgt_x = av->target_gaze_x;
    int16_t tgt_y = av->target_gaze_y;
    if (m->state == CHARM_STATE_THINKING) {
        tgt_x = (int16_t)tri_wave(now, 1600, 8);
        tgt_y = -4;
    } else if (m->state == CHARM_STATE_IDLE && tgt_x == 0 && tgt_y == 0) {
        /* Subtle occasional curious glance */
        uint32_t slot = (now / 2600) % 5;
        if (slot == 1)      { tgt_x =  5; tgt_y = -2; }
        else if (slot == 3) { tgt_x = -5; tgt_y =  1; }
    }
    av->gaze_x = (int16_t)(av->gaze_x + ((tgt_x - av->gaze_x) / 3));
    av->gaze_y = (int16_t)(av->gaze_y + ((tgt_y - av->gaze_y) / 3));

    /* 4. Natural blinking & expressive eye geometry */
    if (now >= av->next_blink_ms) {
        av->blink_end_ms  = now + 135;
        av->next_blink_ms = now + 2900 + ((now * 17) % 2100);
    }
    bool blinking = (now < av->blink_end_ms);

    int32_t eye_w = 15;
    int32_t eye_h = 22;
    if (blinking) {
        eye_w = 17;
        eye_h = 3;
    } else if (is_happy) {
        /* Joyful curved-squint eyes */
        eye_w = 18;
        eye_h = 9;
    } else if (m->state == CHARM_STATE_LISTENING) {
        /* Wide attentive eyes */
        eye_w = 17;
        eye_h = 25;
    } else if (m->state == CHARM_STATE_THINKING) {
        /* Focused narrower eyes */
        eye_w = 15;
        eye_h = 15;
    } else if (m->state == CHARM_STATE_SPEAKING) {
        eye_w = 16;
        eye_h = 19;
    }

    lv_obj_set_size(av->eye_l, eye_w, eye_h);
    lv_obj_set_size(av->eye_r, eye_w, eye_h);
    lv_obj_align(av->eye_l, LV_ALIGN_CENTER, -18 + av->gaze_x, -6 + av->gaze_y);
    lv_obj_align(av->eye_r, LV_ALIGN_CENTER,  18 + av->gaze_x, -6 + av->gaze_y);

    if (eye_h <= 10) {
        lv_obj_add_flag(av->glint_l, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(av->glint_r, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(av->glint_l, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(av->glint_r, LV_OBJ_FLAG_HIDDEN);
    }

    /* Blush cheeks */
    lv_opa_t blush_opa = is_happy ? LV_OPA_60 : (m->state == CHARM_STATE_SPEAKING ? LV_OPA_30 : LV_OPA_0);
    lv_obj_set_style_bg_opa(av->blush_l, blush_opa, 0);
    lv_obj_set_style_bg_opa(av->blush_r, blush_opa, 0);
    lv_obj_align(av->blush_l, LV_ALIGN_CENTER, -28 + av->gaze_x / 2, 11 + av->gaze_y / 2);
    lv_obj_align(av->blush_r, LV_ALIGN_CENTER,  28 + av->gaze_x / 2, 11 + av->gaze_y / 2);

    /* 5. Mouth / 5-bar Equalizer Strip */
    for (int i = 0; i < 5; i++) {
        int32_t x_off = (i - 2) * 9 + av->gaze_x / 2;
        int32_t y_off = 21 + av->gaze_y / 2;
        int32_t bw = 5;
        int32_t bh = 5;
        lv_opa_t opa = LV_OPA_COVER;

        if (m->state == CHARM_STATE_SPEAKING) {
            if (m->live_audio) {
                bh = 4 + ((m->eq_bands[i] * 17) / 100);
            } else {
                int32_t center_weight = (i == 2) ? 10 : ((i == 1 || i == 3) ? 8 : 5);
                int32_t wobble = tri_wave(now + (uint32_t)(i * 110), 380, 5);
                bh = 5 + ((m->audio_level * center_weight) / 70) + wobble;
            }
            if (bh < 4) bh = 4;
            if (bh > 22) bh = 22;
        } else if (m->state == CHARM_STATE_LISTENING) {
            if (m->live_audio) {
                bh = 4 + ((m->eq_bands[i] * 16) / 100);
            } else {
                int32_t wobble = tri_wave(now + (uint32_t)(i * 140), 520, 4);
                bh = 4 + ((m->audio_level * 8) / 100) + wobble;
            }
            if (bh < 4) bh = 4;
            if (bh > 20) bh = 20;
        } else if (m->state == CHARM_STATE_THINKING) {
            /* Bouncing 3-dot ellipsis */
            if (i == 0 || i == 4) {
                opa = LV_OPA_0;
            } else {
                int32_t bounce = tri_wave(now + (uint32_t)(i * 170), 660, 4);
                bw = 6;
                bh = 6;
                y_off += bounce;
            }
        } else {
            /* Gentle friendly smile pill in IDLE */
            if (i == 2) {
                bw = is_happy ? 20 : 14;
                bh = is_happy ? 7  : 4;
                opa = LV_OPA_90;
            } else {
                opa = LV_OPA_0;
            }
        }

        lv_obj_set_size(av->eq_bars[i], bw, bh);
        lv_obj_set_style_bg_opa(av->eq_bars[i], opa, 0);
        lv_obj_align(av->eq_bars[i], LV_ALIGN_CENTER, x_off, y_off);
    }
}
