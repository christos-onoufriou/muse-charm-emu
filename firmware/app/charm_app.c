#include "charm_app.h"
#include "charm_audio.h"
#include "charm_ui.h"
#include "../board_config.h"
#include "lvgl.h"
#include <string.h>

/*
 * Partial RGB565 double buffers sized for ESP32 internal DMA SRAM:
 * 240 * 40 * 2 bytes = 19.2 KB per buffer (38.4 KB total).
 */
static uint16_t s_draw_buf1[CHARM_DISP_HOR_RES * CHARM_DRAW_BUF_LINES];
static uint16_t s_draw_buf2[CHARM_DISP_HOR_RES * CHARM_DRAW_BUF_LINES];

static charm_hal_t          s_hal;
static charm_model_t        s_model;
static charm_ui_t           s_ui;
static charm_touch_state_t  s_last_touch;
static lv_display_t        *s_disp = NULL;
static lv_indev_t          *s_indev = NULL;
static uint32_t             s_last_tick_ms = 0;
static bool                 s_initialized = false;

static void lvgl_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    if (s_hal.display_flush) {
        s_hal.display_flush((const uint16_t *)px_map,
                            area->x1, area->y1,
                            area->x2, area->y2,
                            s_hal.user_ctx);
    }
    lv_display_flush_ready(disp);
}

static void lvgl_touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    if (s_hal.touch_read) {
        s_hal.touch_read(&s_last_touch, s_hal.user_ctx);
    }
    data->point.x = s_last_touch.x;
    data->point.y = s_last_touch.y;
    data->state   = s_last_touch.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void on_ui_event(charm_event_t evt, void *ctx) {
    (void)ctx;
    charm_model_dispatch(&s_model, evt, &s_hal);
}

bool charm_app_init(const charm_hal_t *hal) {
    if (!hal || !hal->millis || !hal->display_flush) {
        return false;
    }
    s_hal = *hal;
    s_last_touch = (charm_touch_state_t){0};

    lv_init();

    s_disp = lv_display_create(CHARM_DISP_HOR_RES, CHARM_DISP_VER_RES);
    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(s_disp, lvgl_flush_cb);
    lv_display_set_buffers(s_disp,
                           s_draw_buf1,
                           s_draw_buf2,
                           sizeof(s_draw_buf1),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);

    s_indev = lv_indev_create();
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, lvgl_touch_read_cb);

    if (s_hal.display_set_backlight) {
        s_hal.display_set_backlight(100, s_hal.user_ctx);
    }

    uint32_t now = s_hal.millis(s_hal.user_ctx);
    s_last_tick_ms = now;

    charm_audio_init(&s_hal);
    charm_model_init(&s_model, now);
    charm_ui_init(&s_ui, &s_hal, on_ui_event, NULL);

    if (s_hal.log_line) {
        s_hal.log_line("CHARM_APP", "Initialized " CHARM_BOARD_NAME, s_hal.user_ctx);
    }

    s_initialized = true;
    return true;
}

void charm_app_tick(void) {
    if (!s_initialized) return;

    uint32_t now = s_hal.millis(s_hal.user_ctx);
    uint32_t delta = now - s_last_tick_ms;
    s_last_tick_ms = now;
    if (delta > 0) {
        lv_tick_inc(delta);
    }

    if (s_hal.button_read) {
        charm_button_state_t btn = {0};
        s_hal.button_read(&btn, s_hal.user_ctx);
        charm_model_process_buttons(&s_model, &btn, now, &s_hal);
    }

    charm_audio_tick(now);
    charm_model_update(&s_model, now, &s_hal);
    charm_ui_sync(&s_ui, &s_model, &s_last_touch);

    lv_timer_handler();
}

void charm_app_trigger_event(charm_event_t evt) {
    if (!s_initialized) return;
    charm_model_dispatch(&s_model, evt, &s_hal);
    charm_ui_sync(&s_ui, &s_model, &s_last_touch);
}

void charm_app_set_theme(charm_theme_id_t theme) {
    if (!s_initialized) return;
    if (theme < CHARM_THEME_COUNT) {
        s_model.theme = theme;
        charm_ui_sync(&s_ui, &s_model, &s_last_touch);
    }
}

charm_state_t charm_app_get_state(void) {
    return s_model.state;
}

void charm_app_toggle_mic_mute(void) {
    charm_audio_set_muted(!charm_audio_is_muted());
}

void charm_app_toggle_echo(void) {
    charm_audio_set_echo_enabled(!charm_audio_is_echo_enabled());
}

void charm_app_get_audio_status(charm_audio_status_t *out) {
    charm_audio_get_status(out);
}
