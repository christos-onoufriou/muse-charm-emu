# Muse Charm Emulator (ESP32-Portable LVGL 9.2)

A standalone **Muse Charm** hardware emulator built in pure **C11 + LVGL v9.2** with a strict Hardware Abstraction Layer (`charm_hal_t`), so **100% of the firmware under `firmware/`** transfers directly onto an **ESP32-S3** (ESP-IDF or PlatformIO) with zero code changes.

## Project Structure

```text
muse-charm-emu/
├── Makefile                        # Native macOS build (clang + Cocoa, zero extra deps)
├── third_party/lvgl/               # Official LVGL v9.2.2
├── firmware/                       # 100% ESP32-portable C11 code (NO desktop headers)
│   ├── lv_conf.h                   # RGB565, 96 KB heap (fits internal ESP32-S3 SRAM)
│   ├── board_config.h              # 240x280 (2" rounded OLED) & 320x240 (BOX-3/CoreS3)
│   ├── hal/
│   │   ├── charm_hal.h             # Display, touch, side button/fingerprint, haptics, power
│   │   └── charm_audio_hal.h       # Portable 16 kHz mono PCM mic & speaker HAL
│   └── app/
│       ├── charm_audio.[ch]        # Integer RMS, 5-band EQ, adaptive VAD, chimes, PCM loopback
│       ├── charm_state.[ch]        # FSM: LOCKED -> IDLE -> LISTENING -> THINKING -> SPEAKING / FIDGET
│       ├── charm_avatar.[ch]       # Animated expressive Muse avatar + 4 themes/outfits
│       ├── charm_fidget.[ch]       # Interactive "Orbit Pop" tactile fidget mini-game
│       ├── charm_ui.[ch]           # Adaptive OLED UI, lock screen, status bar, dock
│       └── charm_app.[ch]          # LVGL init, RGB565 partial double-buffer, tick loop
└── targets/
    ├── macos/
    │   ├── main_macos.m            # Native macOS Cocoa hardware shell + OLED + live mic meter
    │   └── macos_audio.[ch]        # Native macOS AudioToolbox 16 kHz PCM mic & speaker HAL
    ├── web/
    │   ├── main_web.c              # Emscripten WebAssembly HAL (Canvas + Web Audio PCM bridge)
    │   ├── index.html              # Interactive browser hardware shell & HUD
    │   └── charm_web.js            # ES6 Wasm loader, touch/button/keyboard & Web Audio driver
    └── esp32/                      # Ready-to-flash ESP-IDF & PlatformIO configs
        ├── CMakeLists.txt
        ├── sdkconfig.defaults
        ├── platformio.ini
        └── main/
            ├── CMakeLists.txt
            └── main_esp32.c        # esp_lcd SPI DMA + GPIO button + LEDC backlight/haptics
```

## Run on macOS (Zero Extra Dependencies)

On a fresh clone, fetch LVGL v9.2.2 once with `make setup`:

```bash
# First-time setup after git clone
make setup

# Build and launch the interactive Muse Charm emulator (default: 280x280 Muse Charm squircle OLED)
make run

# Or build in 320x240 landscape mode (ESP32-S3-BOX-3 / M5Stack CoreS3 layout)
make clean && make BOARD=CHARM_BOARD_BOX3_320X240 run

# Render headless verification snapshots of every UI state to snapshots/
make snapshot
```

## Run in a Browser (WebAssembly)

Compiles the exact same `firmware/` and `third_party/lvgl/` C11 code to WebAssembly via Emscripten (`~/.emsdk`):

```bash
# Build static browser bundle into targets/web/dist/ and serve on http://localhost:8080
make serve-web
```

### Controls
- **OLED Touchscreen:** Click/drag directly on the simulated OLED screen (avatar eyes track your finger; tap avatar to make it wink/blush; use bottom dock buttons `Talk`, `Style`, `Fidget`).
- **Side Power / Fingerprint Button:** Click & hold the physical button on the right edge of the Charm shell (or hold `Space`):
  - While **Locked**: hold ~0.45s to fill the biometric ring and unlock (or tap the on-screen ring).
  - While **Idle**: hold to Push-to-Talk (`Listening` → release → `Thinking` → `Speaking`), short-tap for a quick voice turn, or **double-click** to lock.
  - While **Fidget**: short-tap to return home.
- **Keyboard Shortcuts:**
  - `Space` — Side button / Push-to-Talk (records live 16 kHz mic PCM; plays back voice loopback on release)
  - `F` — Hold fingerprint sensor
  - `T` — Cycle avatar style (`Aurora`, `Solaris`, `Emerald`, `Cyber`)
  - `G` — Open / close `Orbit Pop` fidget game (with synthesized pop chimes)
  - `M` — Mute / unmute live microphone
  - `E` — Toggle voice loopback echo vs. mock assistant captions
  - `L` — Lock / unlock
  - `C` — Toggle USB-C charging telemetry
  - `S` — Save current OLED frame as PNG into `snapshots/`

## Transfer to ESP32-S3

All application logic lives in `firmware/` and depends only on **LVGL v9.2** and `firmware/hal/charm_hal.h`.

### Option A: ESP-IDF (v5.x)
```bash
cd targets/esp32
idf.py set-target esp32s3
idf.py build flash monitor
```

### Option B: PlatformIO
```bash
cd targets/esp32
pio run -e esp32s3_240x280 -t upload
```

Before flashing your specific board, update the SPI/GPIO pin defines at the top of `targets/esp32/main/main_esp32.c` (pre-configured for Waveshare ESP32-S3-Touch-LCD-1.69 / 240×280 ST7789V2) and wire your I2C touch driver (`CST816S` / `FT6336`) inside `esp_touch_read()`.
