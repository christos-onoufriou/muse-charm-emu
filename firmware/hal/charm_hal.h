#ifndef CHARM_HAL_H
#define CHARM_HAL_H

#include <stdbool.h>
#include <stdint.h>
#include "charm_audio_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Muse Charm Hardware Abstraction Layer (HAL)
 * -------------------------------------------
 * Everything inside firmware/ talks exclusively to this interface.
 * Swapping between the macOS desktop simulator and an ESP32-S3 board
 * only requires implementing these callbacks in targets/<platform>/.
 */

typedef struct {
    bool    pressed;
    int16_t x;
    int16_t y;
} charm_touch_state_t;

typedef struct {
    bool side_pressed;        /* Physical side power / push-to-talk button */
    bool fingerprint_touched; /* Capacitive fingerprint sensor embedded in side button */
} charm_button_state_t;

typedef enum {
    CHARM_HAPTIC_TICK = 0,    /* Ultra-crisp micro tick (scrolling, hover) */
    CHARM_HAPTIC_TAP,         /* Button / bubble tap */
    CHARM_HAPTIC_UNLOCK,      /* Biometric double-pulse unlock */
    CHARM_HAPTIC_LISTEN,      /* Push-to-talk start confirmation */
    CHARM_HAPTIC_ALERT,       /* Error / locked reminder */
    CHARM_HAPTIC_POP          /* Fidget pop burst */
} charm_haptic_pattern_t;

typedef struct {
    uint8_t battery_pct;      /* 0..100 */
    bool    charging;
    uint8_t signal_bars;      /* 0..4 (Wi-Fi or 5G RedCap) */
    bool    wifi_connected;
    bool    ble_paired;
} charm_power_info_t;

typedef struct {
    /* Push a rectangular region of RGB565 pixels to the physical/emulated OLED. */
    void (*display_flush)(const uint16_t *rgb565_buf,
                          int32_t x1, int32_t y1,
                          int32_t x2, int32_t y2,
                          void *user_ctx);

    /* Optional backlight brightness (0..100). */
    void (*display_set_backlight)(uint8_t percent, void *user_ctx);

    /* Poll capacitive touchscreen coordinates in display pixels. */
    void (*touch_read)(charm_touch_state_t *out, void *user_ctx);

    /* Poll physical side button & fingerprint capacitive sensor. */
    void (*button_read)(charm_button_state_t *out, void *user_ctx);

    /* Trigger LRA haptic actuator (visual shake + subtle tick on macOS). */
    void (*haptic_trigger)(charm_haptic_pattern_t pattern, void *user_ctx);

    /* Poll battery & radio telemetry. */
    void (*power_read)(charm_power_info_t *out, void *user_ctx);

    /* Monotonic millisecond clock. */
    uint32_t (*millis)(void *user_ctx);

    /* Optional structured logging callback (ESP_LOGI on ESP32, stderr on macOS). */
    void (*log_line)(const char *tag, const char *msg, void *user_ctx);

    /* Portable 16 kHz mono PCM audio interface (mic capture + speaker playback). */
    charm_audio_hal_t audio;

    void *user_ctx;
} charm_hal_t;

#ifdef __cplusplus
}
#endif

#endif /* CHARM_HAL_H */
