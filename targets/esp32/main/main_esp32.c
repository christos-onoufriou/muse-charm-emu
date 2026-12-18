/*
 * Muse Charm — ESP-IDF Target Runner (ESP32-S3)
 * ---------------------------------------------
 * Connects the exact same portable firmware/ (LVGL 9.2 + app state machine)
 * to ESP32-S3 peripherals via charm_hal_t:
 *   - SPI DMA OLED/IPS panel via esp_lcd (ST7789V2 240x280 default)
 *   - I2C capacitive touch controller (CST816S / FT6336 hook)
 *   - Physical side button GPIO (BOOT / custom power button)
 *   - LEDC PWM backlight & optional LRA haptic motor pin
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "board_config.h"
#include "hal/charm_hal.h"
#include "app/charm_app.h"

/* ============================================================================
 * Pinout Configuration (default: Waveshare ESP32-S3-Touch-LCD-1.69 / 240x280)
 * Adjust these GPIOs to match your specific ESP32-S3 board.
 * ========================================================================== */
#define CHARM_PIN_SPI_SCLK      6
#define CHARM_PIN_SPI_MOSI      7
#define CHARM_PIN_LCD_CS        5
#define CHARM_PIN_LCD_DC        4
#define CHARM_PIN_LCD_RST       8
#define CHARM_PIN_LCD_BL       15
#define CHARM_PIN_SIDE_BTN      0   /* BOOT button on most ESP32-S3 devkits */
#define CHARM_PIN_HAPTIC       -1   /* Optional LRA / vibration motor GPIO */

/* Optional I2S Audio Pins (INMP441/ES7210 Mic + MAX98357A/ES8311 Amp) */
#define CHARM_ENABLE_I2S_AUDIO  0   /* Set to 1 once your board's I2S pins are wired */
#define CHARM_PIN_I2S_MIC_BCLK 41
#define CHARM_PIN_I2S_MIC_WS   42
#define CHARM_PIN_I2S_MIC_DIN   2
#define CHARM_PIN_I2S_SPK_BCLK 17
#define CHARM_PIN_I2S_SPK_WS   18
#define CHARM_PIN_I2S_SPK_DOUT 16

#define CHARM_LCD_SPI_HOST      SPI2_HOST
#define CHARM_LCD_PIXEL_CLK_HZ  (40 * 1000 * 1000)

/* Many 240x280 ST7789 panels have a 20px vertical offset in 240x320 GRAM */
#define CHARM_LCD_GAP_X         0
#define CHARM_LCD_GAP_Y         20

static const char *TAG = "CHARM_ESP32";
static esp_lcd_panel_handle_t s_panel = NULL;
static i2s_chan_handle_t      s_i2s_rx = NULL;
static i2s_chan_handle_t      s_i2s_tx = NULL;

/* ============================================================================
 * HAL Callback Implementations
 * ========================================================================== */

static void esp_display_flush(const uint16_t *rgb565_buf,
                              int32_t x1, int32_t y1,
                              int32_t x2, int32_t y2,
                              void *user_ctx) {
    (void)user_ctx;
    if (!s_panel) return;

    /*
     * Note: Most SPI ST7789/ILI9341 panels expect big-endian RGB565 bytes.
     * Swap bytes in-place before DMA if colors appear inverted on your panel,
     * or call lv_draw_sw_rgb565_swap() here.
     */
    esp_lcd_panel_draw_bitmap(s_panel, x1, y1, x2 + 1, y2 + 1, rgb565_buf);
}

static void esp_display_set_backlight(uint8_t percent, void *user_ctx) {
    (void)user_ctx;
    if (CHARM_PIN_LCD_BL < 0) return;
    uint32_t duty = (percent * 255U) / 100U;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void esp_touch_read(charm_touch_state_t *out, void *user_ctx) {
    (void)user_ctx;
    /*
     * Hook your I2C touch driver here (e.g., esp_lcd_touch_cst816s / ft5x06):
     *   esp_lcd_touch_read_data(tp);
     *   out->pressed = esp_lcd_touch_get_coordinates(tp, &x, &y, NULL, &cnt, 1) && cnt > 0;
     *   out->x = x; out->y = y;
     */
    out->pressed = false;
    out->x = 0;
    out->y = 0;
}

static void esp_button_read(charm_button_state_t *out, void *user_ctx) {
    (void)user_ctx;
    bool down = (gpio_get_level(CHARM_PIN_SIDE_BTN) == 0);
    out->side_pressed        = down;
    out->fingerprint_touched = down;
}

static void esp_haptic_trigger(charm_haptic_pattern_t pattern, void *user_ctx) {
    (void)user_ctx;
    if (CHARM_PIN_HAPTIC < 0) return;
    uint32_t ms = (pattern == CHARM_HAPTIC_UNLOCK) ? 45 : 18;
    gpio_set_level(CHARM_PIN_HAPTIC, 1);
    vTaskDelay(pdMS_TO_TICKS(ms));
    gpio_set_level(CHARM_PIN_HAPTIC, 0);
}

static void esp_power_read(charm_power_info_t *out, void *user_ctx) {
    (void)user_ctx;
    /* Replace with ADC battery divider / PMIC (AXP2101 / BQ27441) readout */
    out->battery_pct    = 92;
    out->charging       = false;
    out->signal_bars    = 4;
    out->wifi_connected = true;
    out->ble_paired     = true;
}

static uint32_t esp_millis(void *user_ctx) {
    (void)user_ctx;
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static void esp_log_line(const char *tag, const char *msg, void *user_ctx) {
    (void)user_ctx;
    ESP_LOGI(tag, "%s", msg);
}

/* ============================================================================
 * ESP32-S3 I2S Audio HAL (maps 1:1 to firmware/hal/charm_audio_hal.h)
 * ========================================================================== */

static bool esp_audio_start_mic(uint32_t sample_rate_hz, void *user_ctx) {
    (void)user_ctx;
#if CHARM_ENABLE_I2S_AUDIO
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    if (i2s_new_channel(&chan_cfg, NULL, &s_i2s_rx) != ESP_OK) return false;

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate_hz),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = CHARM_PIN_I2S_MIC_BCLK,
            .ws   = CHARM_PIN_I2S_MIC_WS,
            .dout = I2S_GPIO_UNUSED,
            .din  = CHARM_PIN_I2S_MIC_DIN,
        },
    };
    if (i2s_channel_init_std_mode(s_i2s_rx, &std_cfg) != ESP_OK) return false;
    return (i2s_channel_enable(s_i2s_rx) == ESP_OK);
#else
    (void)sample_rate_hz;
    return false;
#endif
}

static void esp_audio_stop_mic(void *user_ctx) {
    (void)user_ctx;
    if (s_i2s_rx) {
        i2s_channel_disable(s_i2s_rx);
        i2s_del_channel(s_i2s_rx);
        s_i2s_rx = NULL;
    }
}

static size_t esp_audio_read_mic_pcm(int16_t *dst, size_t max_samples, void *user_ctx) {
    (void)user_ctx;
    if (!s_i2s_rx || !dst || max_samples == 0) return 0;
    size_t bytes_read = 0;
    esp_err_t err = i2s_channel_read(s_i2s_rx, dst, max_samples * sizeof(int16_t), &bytes_read, 0);
    return (err == ESP_OK || err == ESP_ERR_TIMEOUT) ? (bytes_read / sizeof(int16_t)) : 0;
}

static bool esp_audio_start_speaker(uint32_t sample_rate_hz, void *user_ctx) {
    (void)user_ctx;
#if CHARM_ENABLE_I2S_AUDIO
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    if (i2s_new_channel(&chan_cfg, &s_i2s_tx, NULL) != ESP_OK) return false;

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate_hz),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = CHARM_PIN_I2S_SPK_BCLK,
            .ws   = CHARM_PIN_I2S_SPK_WS,
            .dout = CHARM_PIN_I2S_SPK_DOUT,
            .din  = I2S_GPIO_UNUSED,
        },
    };
    if (i2s_channel_init_std_mode(s_i2s_tx, &std_cfg) != ESP_OK) return false;
    return (i2s_channel_enable(s_i2s_tx) == ESP_OK);
#else
    (void)sample_rate_hz;
    return false;
#endif
}

static void esp_audio_stop_speaker(void *user_ctx) {
    (void)user_ctx;
    if (s_i2s_tx) {
        i2s_channel_disable(s_i2s_tx);
        i2s_del_channel(s_i2s_tx);
        s_i2s_tx = NULL;
    }
}

static size_t esp_audio_write_speaker_pcm(const int16_t *src, size_t sample_count, void *user_ctx) {
    (void)user_ctx;
    if (!s_i2s_tx || !src || sample_count == 0) return 0;
    size_t bytes_written = 0;
    esp_err_t err = i2s_channel_write(s_i2s_tx, src, sample_count * sizeof(int16_t), &bytes_written, 0);
    return (err == ESP_OK || err == ESP_ERR_TIMEOUT) ? (bytes_written / sizeof(int16_t)) : 0;
}

static size_t esp_audio_speaker_buffered(void *user_ctx) {
    (void)user_ctx;
    return 0;
}

static bool esp_audio_is_mic_active(void *user_ctx) {
    (void)user_ctx;
    return (s_i2s_rx != NULL);
}

/* ============================================================================
 * Hardware Peripheral Initialization
 * ========================================================================== */

static void init_display_hw(void) {
    spi_bus_config_t buscfg = {
        .sclk_io_num     = CHARM_PIN_SPI_SCLK,
        .mosi_io_num     = CHARM_PIN_SPI_MOSI,
        .miso_io_num     = -1,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = CHARM_DISP_HOR_RES * CHARM_DRAW_BUF_LINES * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(CHARM_LCD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num       = CHARM_PIN_LCD_DC,
        .cs_gpio_num       = CHARM_PIN_LCD_CS,
        .pclk_hz           = CHARM_LCD_PIXEL_CLK_HZ,
        .lcd_cmd_bits      = 8,
        .lcd_param_bits    = 8,
        .spi_mode          = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)CHARM_LCD_SPI_HOST,
                                             &io_config, &io_handle));

    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = CHARM_PIN_LCD_RST,
        .rgb_ele_order  = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_config, &s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_panel, CHARM_LCD_GAP_X, CHARM_LCD_GAP_Y));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));

    if (CHARM_PIN_LCD_BL >= 0) {
        ledc_timer_config_t bl_timer = {
            .speed_mode      = LEDC_LOW_SPEED_MODE,
            .duty_resolution = LEDC_TIMER_8_BIT,
            .timer_num       = LEDC_TIMER_0,
            .freq_hz         = 5000,
            .clk_cfg         = LEDC_AUTO_CLK,
        };
        ledc_timer_config(&bl_timer);

        ledc_channel_config_t bl_chan = {
            .gpio_num   = CHARM_PIN_LCD_BL,
            .speed_mode = LEDC_LOW_SPEED_MODE,
            .channel    = LEDC_CHANNEL_0,
            .timer_sel  = LEDC_TIMER_0,
            .duty       = 255,
            .hpoint     = 0,
        };
        ledc_channel_config(&bl_chan);
    }
}

static void init_gpio_hw(void) {
    gpio_config_t btn_cfg = {
        .pin_bit_mask = (1ULL << CHARM_PIN_SIDE_BTN),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&btn_cfg);

    if (CHARM_PIN_HAPTIC >= 0) {
        gpio_config_t hap_cfg = {
            .pin_bit_mask = (1ULL << CHARM_PIN_HAPTIC),
            .mode         = GPIO_MODE_OUTPUT,
        };
        gpio_config(&hap_cfg);
        gpio_set_level(CHARM_PIN_HAPTIC, 0);
    }
}

void app_main(void) {
    ESP_LOGI(TAG, "Starting Muse Charm Firmware (%s)", CHARM_BOARD_NAME);
    init_gpio_hw();
    init_display_hw();

    charm_hal_t hal = {
        .display_flush         = esp_display_flush,
        .display_set_backlight = esp_display_set_backlight,
        .touch_read            = esp_touch_read,
        .button_read           = esp_button_read,
        .haptic_trigger        = esp_haptic_trigger,
        .power_read            = esp_power_read,
        .millis                = esp_millis,
        .log_line              = esp_log_line,
        .audio = {
            .start_mic                = esp_audio_start_mic,
            .stop_mic                 = esp_audio_stop_mic,
            .read_mic_pcm             = esp_audio_read_mic_pcm,
            .start_speaker            = esp_audio_start_speaker,
            .stop_speaker             = esp_audio_stop_speaker,
            .write_speaker_pcm        = esp_audio_write_speaker_pcm,
            .speaker_buffered_samples = esp_audio_speaker_buffered,
            .is_mic_active            = esp_audio_is_mic_active,
        },
        .user_ctx              = NULL,
    };

    if (!charm_app_init(&hal)) {
        ESP_LOGE(TAG, "charm_app_init failed");
        return;
    }

    while (1) {
        charm_app_tick();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
