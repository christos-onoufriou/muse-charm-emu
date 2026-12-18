/*
 * Muse Charm — WebAssembly (Emscripten) HAL Target
 * ------------------------------------------------
 * Compiles the exact same portable firmware/ (LVGL 9.2 + DSP/VAD/chimes + UI)
 * into a browser-ready ES6 WebAssembly module.
 *
 * Boundary design:
 *   - Framebuffer is a single contiguous RGBA8888 buffer in Wasm linear memory
 *     read in one shot by JS ImageData after web_tick().
 *   - Audio crosses in bulk 16 kHz mono Int16 chunks (never per-sample calls).
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <emscripten/emscripten.h>

#include "board_config.h"
#include "hal/charm_hal.h"
#include "app/charm_app.h"
#include "app/charm_audio.h"

#define WEB_MIC_RING_CAP  32768U  /* Power of 2 (~2s @ 16 kHz) */
#define WEB_SPK_RING_CAP  65536U  /* Power of 2 (~4s @ 16 kHz) */
#define WEB_IO_CHUNK_MAX  4096U

typedef struct {
    int16_t *data;
    uint32_t cap;
    uint32_t mask;
    uint32_t rd;
    uint32_t wr;
} web_ring_t;

static uint8_t  s_rgba_fb[CHARM_DISP_HOR_RES * CHARM_DISP_VER_RES * 4];
static bool     s_fb_dirty = false;

static int16_t  s_mic_storage[WEB_MIC_RING_CAP];
static int16_t  s_spk_storage[WEB_SPK_RING_CAP];
static int16_t  s_mic_staging[WEB_IO_CHUNK_MAX];
static int16_t  s_spk_staging[WEB_IO_CHUNK_MAX];

static web_ring_t s_mic_ring = { s_mic_storage, WEB_MIC_RING_CAP, WEB_MIC_RING_CAP - 1U, 0, 0 };
static web_ring_t s_spk_ring = { s_spk_storage, WEB_SPK_RING_CAP, WEB_SPK_RING_CAP - 1U, 0, 0 };

static charm_touch_state_t  s_touch;
static charm_button_state_t s_btn;
static charm_power_info_t   s_power;
static uint32_t             s_now_ms = 0;
static bool                 s_mic_started = false;
static bool                 s_spk_started = false;
static int32_t              s_pending_haptic = -1;

/* ============================================================================
 * Ring Buffer Helpers (single-threaded Wasm main loop)
 * ========================================================================== */

static uint32_t ring_used(const web_ring_t *r) {
    return r->wr - r->rd;
}

static size_t ring_push(web_ring_t *r, const int16_t *src, size_t count) {
    uint32_t free_space = r->cap - (r->wr - r->rd);
    if (count > free_space) count = free_space;
    for (size_t i = 0; i < count; i++) {
        r->data[(r->wr + (uint32_t)i) & r->mask] = src[i];
    }
    r->wr += (uint32_t)count;
    return count;
}

static size_t ring_pop(web_ring_t *r, int16_t *dst, size_t max_count) {
    uint32_t avail = r->wr - r->rd;
    if (max_count > avail) max_count = avail;
    for (size_t i = 0; i < max_count; i++) {
        dst[i] = r->data[(r->rd + (uint32_t)i) & r->mask];
    }
    r->rd += (uint32_t)max_count;
    return max_count;
}

/* ============================================================================
 * charm_hal_t Callbacks
 * ========================================================================== */

static void web_display_flush(const uint16_t *rgb565_buf,
                              int32_t x1, int32_t y1,
                              int32_t x2, int32_t y2,
                              void *user_ctx) {
    (void)user_ctx;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= CHARM_DISP_HOR_RES) x2 = CHARM_DISP_HOR_RES - 1;
    if (y2 >= CHARM_DISP_VER_RES) y2 = CHARM_DISP_VER_RES - 1;

    const uint16_t *src = rgb565_buf;
    for (int32_t y = y1; y <= y2; y++) {
        uint8_t *dst = &s_rgba_fb[(y * CHARM_DISP_HOR_RES + x1) * 4];
        for (int32_t x = x1; x <= x2; x++) {
            uint16_t px = *src++;
            uint8_t r5 = (uint8_t)((px >> 11) & 0x1F);
            uint8_t g6 = (uint8_t)((px >> 5)  & 0x3F);
            uint8_t b5 = (uint8_t)(px & 0x1F);
            *dst++ = (uint8_t)((r5 << 3) | (r5 >> 2));
            *dst++ = (uint8_t)((g6 << 2) | (g6 >> 4));
            *dst++ = (uint8_t)((b5 << 3) | (b5 >> 2));
            *dst++ = 255;
        }
    }
    s_fb_dirty = true;
}

static void web_touch_read(charm_touch_state_t *out, void *user_ctx) {
    (void)user_ctx;
    *out = s_touch;
}

static void web_button_read(charm_button_state_t *out, void *user_ctx) {
    (void)user_ctx;
    *out = s_btn;
}

static void web_haptic_trigger(charm_haptic_pattern_t pattern, void *user_ctx) {
    (void)user_ctx;
    s_pending_haptic = (int32_t)pattern;
}

static void web_power_read(charm_power_info_t *out, void *user_ctx) {
    (void)user_ctx;
    *out = s_power;
}

static uint32_t web_millis(void *user_ctx) {
    (void)user_ctx;
    return s_now_ms;
}

static bool web_audio_start_mic(uint32_t sample_rate_hz, void *user_ctx) {
    (void)sample_rate_hz;
    (void)user_ctx;
    s_mic_started = true;
    return true;
}

static void web_audio_stop_mic(void *user_ctx) {
    (void)user_ctx;
    s_mic_started = false;
}

static size_t web_audio_read_mic_pcm(int16_t *dst, size_t max_samples, void *user_ctx) {
    (void)user_ctx;
    if (!s_mic_started) return 0;
    return ring_pop(&s_mic_ring, dst, max_samples);
}

static bool web_audio_start_speaker(uint32_t sample_rate_hz, void *user_ctx) {
    (void)sample_rate_hz;
    (void)user_ctx;
    s_spk_started = true;
    return true;
}

static void web_audio_stop_speaker(void *user_ctx) {
    (void)user_ctx;
    s_spk_started = false;
}

static size_t web_audio_write_speaker_pcm(const int16_t *src, size_t sample_count, void *user_ctx) {
    (void)user_ctx;
    if (!s_spk_started) return 0;
    return ring_push(&s_spk_ring, src, sample_count);
}

static size_t web_audio_speaker_buffered(void *user_ctx) {
    (void)user_ctx;
    return (size_t)ring_used(&s_spk_ring);
}

static bool web_audio_is_mic_active(void *user_ctx) {
    (void)user_ctx;
    return s_mic_started;
}

/* ============================================================================
 * Exported JavaScript API
 * ========================================================================== */

EMSCRIPTEN_KEEPALIVE int web_init(uint32_t initial_ms) {
    memset(s_rgba_fb, 0, sizeof(s_rgba_fb));
    s_touch = (charm_touch_state_t){0};
    s_btn   = (charm_button_state_t){0};
    s_power = (charm_power_info_t){
        .battery_pct    = 88,
        .charging       = false,
        .signal_bars    = 4,
        .wifi_connected = true,
        .ble_paired     = true,
    };
    s_now_ms = initial_ms;
    s_pending_haptic = -1;

    charm_hal_t hal = {
        .display_flush         = web_display_flush,
        .display_set_backlight = NULL,
        .touch_read            = web_touch_read,
        .button_read           = web_button_read,
        .haptic_trigger        = web_haptic_trigger,
        .power_read            = web_power_read,
        .millis                = web_millis,
        .log_line              = NULL,
        .audio = {
            .start_mic                = web_audio_start_mic,
            .stop_mic                 = web_audio_stop_mic,
            .read_mic_pcm             = web_audio_read_mic_pcm,
            .start_speaker            = web_audio_start_speaker,
            .stop_speaker             = web_audio_stop_speaker,
            .write_speaker_pcm        = web_audio_write_speaker_pcm,
            .speaker_buffered_samples = web_audio_speaker_buffered,
            .is_mic_active            = web_audio_is_mic_active,
        },
        .user_ctx = NULL,
    };

    /* Start muted until browser user grants mic access; speaker chimes work immediately */
    bool ok = charm_app_init(&hal);
    if (ok) {
        charm_audio_set_muted(true);
    }
    return ok ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int web_tick(uint32_t now_ms) {
    s_now_ms = now_ms;
    s_fb_dirty = false;
    charm_app_tick();
    return s_fb_dirty ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE uint8_t *web_get_fb_ptr(void)       { return s_rgba_fb; }
EMSCRIPTEN_KEEPALIVE int      web_get_width(void)        { return CHARM_DISP_HOR_RES; }
EMSCRIPTEN_KEEPALIVE int      web_get_height(void)       { return CHARM_DISP_VER_RES; }
EMSCRIPTEN_KEEPALIVE int      web_get_corner_radius(void){ return CHARM_DISP_CORNER_RADIUS; }

EMSCRIPTEN_KEEPALIVE void web_set_touch(int pressed, int x, int y) {
    s_touch.pressed = (pressed != 0);
    s_touch.x = (int16_t)x;
    s_touch.y = (int16_t)y;
}

EMSCRIPTEN_KEEPALIVE void web_set_button(int side_pressed, int fp_touched) {
    s_btn.side_pressed        = (side_pressed != 0);
    s_btn.fingerprint_touched = (fp_touched != 0);
}

EMSCRIPTEN_KEEPALIVE void web_trigger_event(int evt_id) {
    charm_app_trigger_event((charm_event_t)evt_id);
}

EMSCRIPTEN_KEEPALIVE int web_get_state(void) {
    return (int)charm_app_get_state();
}

EMSCRIPTEN_KEEPALIVE void web_toggle_charging(void) {
    s_power.charging = !s_power.charging;
}

EMSCRIPTEN_KEEPALIVE void web_set_mic_muted(int muted) {
    charm_audio_set_muted(muted != 0);
}

EMSCRIPTEN_KEEPALIVE void web_toggle_mic_mute(void) {
    charm_app_toggle_mic_mute();
}

EMSCRIPTEN_KEEPALIVE void web_toggle_echo(void) {
    charm_app_toggle_echo();
}

EMSCRIPTEN_KEEPALIVE int web_consume_haptic(void) {
    int h = s_pending_haptic;
    s_pending_haptic = -1;
    return h;
}

/* Bulk PCM Audio Buffers */
EMSCRIPTEN_KEEPALIVE int16_t *web_get_mic_in_ptr(void) { return s_mic_staging; }
EMSCRIPTEN_KEEPALIVE int      web_get_io_chunk_max(void){ return WEB_IO_CHUNK_MAX; }

EMSCRIPTEN_KEEPALIVE void web_push_mic_pcm(int sample_count) {
    if (sample_count <= 0) return;
    if (sample_count > (int)WEB_IO_CHUNK_MAX) sample_count = (int)WEB_IO_CHUNK_MAX;
    ring_push(&s_mic_ring, s_mic_staging, (size_t)sample_count);
}

EMSCRIPTEN_KEEPALIVE int16_t *web_get_spk_out_ptr(void) { return s_spk_staging; }

EMSCRIPTEN_KEEPALIVE int web_drain_spk_pcm(int max_samples) {
    if (max_samples <= 0) return 0;
    if (max_samples > (int)WEB_IO_CHUNK_MAX) max_samples = (int)WEB_IO_CHUNK_MAX;
    return (int)ring_pop(&s_spk_ring, s_spk_staging, (size_t)max_samples);
}

/*
 * Packed 32-bit audio telemetry so JS reads all meter state in 1 Wasm call:
 *   bits  0..7:  active level (0..100)
 *   bits  8..15: flags (bit0=mic_muted, bit1=vad_active, bit2=echo_enabled, bit3=is_playing)
 */
EMSCRIPTEN_KEEPALIVE uint32_t web_get_audio_telemetry(void) {
    charm_audio_status_t st;
    charm_app_get_audio_status(&st);
    uint32_t lvl = st.is_playing ? st.spk_rms : st.mic_rms;
    uint32_t flags = 0;
    if (st.mic_muted)    flags |= (1U << 0);
    if (st.vad_active)   flags |= (1U << 1);
    if (st.echo_enabled) flags |= (1U << 2);
    if (st.is_playing)   flags |= (1U << 3);
    return (lvl & 0xFFU) | ((flags & 0xFFU) << 8);
}
