#ifndef CHARM_BOARD_CONFIG_H
#define CHARM_BOARD_CONFIG_H

/*
 * Muse Charm Board Profiles
 * -------------------------
 * Select a target display profile at compile time with:
 *   -DCHARM_BOARD_PROFILE=CHARM_BOARD_CHARM_SQUARE_280 (default: 280x280 Muse Charm squircle OLED)
 *   -DCHARM_BOARD_PROFILE=CHARM_BOARD_OLED_240X280     (240x280 rounded-rect OLED)
 *   -DCHARM_BOARD_PROFILE=CHARM_BOARD_BOX3_320X240     (320x240 ESP32-S3-BOX-3 / M5Stack CoreS3)
 */
#define CHARM_BOARD_OLED_240X280      1
#define CHARM_BOARD_BOX3_320X240      2
#define CHARM_BOARD_CHARM_SQUARE_280  3

#ifndef CHARM_BOARD_PROFILE
#define CHARM_BOARD_PROFILE CHARM_BOARD_CHARM_SQUARE_280
#endif

#if CHARM_BOARD_PROFILE == CHARM_BOARD_CHARM_SQUARE_280
#define CHARM_BOARD_NAME          "Muse Charm 2.0\" OLED (280x280)"
#define CHARM_DISP_HOR_RES        280
#define CHARM_DISP_VER_RES        280
#define CHARM_DISP_CORNER_RADIUS  64
#define CHARM_DISP_HAS_NOTCH      1
#define CHARM_DRAW_BUF_LINES      40
#elif CHARM_BOARD_PROFILE == CHARM_BOARD_OLED_240X280
#define CHARM_BOARD_NAME          "Muse Charm 2.0\" OLED (240x280)"
#define CHARM_DISP_HOR_RES        240
#define CHARM_DISP_VER_RES        280
#define CHARM_DISP_CORNER_RADIUS  38
#define CHARM_DISP_HAS_NOTCH      0
#define CHARM_DRAW_BUF_LINES      40
#elif CHARM_BOARD_PROFILE == CHARM_BOARD_BOX3_320X240
#define CHARM_BOARD_NAME          "ESP32-S3 2.0\" Landscape (320x240)"
#define CHARM_DISP_HOR_RES        320
#define CHARM_DISP_VER_RES        240
#define CHARM_DISP_CORNER_RADIUS  22
#define CHARM_DISP_HAS_NOTCH      0
#define CHARM_DRAW_BUF_LINES      40
#else
#error "Unsupported CHARM_BOARD_PROFILE"
#endif

/* Native 16-bit RGB565 matches ESP32 SPI/QSPI OLED & IPS controllers (ST7789/ILI9341/SH8601) */
#define CHARM_COLOR_DEPTH         16

/* Max seconds of 16 kHz mono PCM buffered for local voice loopback test (4s = 128 KB) */
#ifndef CHARM_LOOPBACK_MAX_SEC
#define CHARM_LOOPBACK_MAX_SEC    4
#endif

#endif /* CHARM_BOARD_CONFIG_H */
