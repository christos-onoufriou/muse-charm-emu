# Muse Charm Emulator — Native macOS Build (Zero External Dependencies)
# Uses the exact same C11 firmware/ and third_party/lvgl/ sources that compile for ESP32.

CC       := clang
OBJC     := clang
BUILD    := build
TARGET   := $(BUILD)/muse-charm-emu

# Select display board profile:
#   CHARM_BOARD_CHARM_SQUARE_280 (default: 280x280 Muse Charm squircle OLED with top camera notch)
#   CHARM_BOARD_OLED_240X280     (240x280 rounded-rect OLED)
#   CHARM_BOARD_BOX3_320X240     (320x240 ESP32-S3-BOX-3 / M5Stack CoreS3)
BOARD    ?= CHARM_BOARD_CHARM_SQUARE_280

INCLUDES := \
	-Ifirmware \
	-Ithird_party \
	-Ithird_party/lvgl

DEFINES  := \
	-DLV_CONF_INCLUDE_SIMPLE \
	-DCHARM_BOARD_PROFILE=$(BOARD)

CFLAGS   := -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter $(INCLUDES) $(DEFINES)
OBJCFLAGS := -fobjc-arc -O2 -Wall -Wextra -Wno-unused-parameter $(INCLUDES) $(DEFINES)
LDFLAGS  := -framework Cocoa -framework CoreGraphics -framework QuartzCore -framework AudioToolbox

# Firmware sources (100% ESP32-portable)
FW_SRCS := \
	firmware/app/charm_audio.c \
	firmware/app/charm_state.c \
	firmware/app/charm_avatar.c \
	firmware/app/charm_fidget.c \
	firmware/app/charm_ui.c \
	firmware/app/charm_app.c

# LVGL v9.2 core C sources (matches what ESP-IDF & PlatformIO compile)
LVGL_SRCS := $(shell find third_party/lvgl/src -name '*.c' \
	! -path '*/draw/nxp/*' \
	! -path '*/draw/renesas/*' \
	! -path '*/draw/vg_lite/*' \
	! -path '*/draw/sdl/*' \
	! -path '*/draw/dma2d/*' \
	! -path '*/draw/sw/blend/helium/*' \
	! -path '*/draw/sw/blend/neon/*' \
	! -path '*/drivers/*' \
	! -path '*/libs/thorvg/*' \
	! -path '*/libs/freetype/*' \
	! -path '*/libs/ffmpeg/*' \
	! -path '*/libs/libpng/*' \
	! -path '*/libs/libjpeg_turbo/*' \
	! -path '*/libs/rlottie/*' \
	! -path '*/others/vg_lite_tvg/*')

MACOS_C_SRCS    := targets/macos/macos_audio.c
MACOS_OBJC_SRCS := targets/macos/main_macos.m

FW_OBJS   := $(patsubst %.c,$(BUILD)/obj/%.o,$(FW_SRCS))
LVGL_OBJS := $(patsubst %.c,$(BUILD)/obj/%.o,$(LVGL_SRCS))
HOST_OBJS := $(patsubst %.c,$(BUILD)/obj/%.o,$(MACOS_C_SRCS)) $(patsubst %.m,$(BUILD)/obj/%.o,$(MACOS_OBJC_SRCS))

.PHONY: all setup run snapshot web serve-web clean

all: $(TARGET)

setup:
	@if [ ! -d third_party/lvgl ]; then \
		mkdir -p third_party && \
		git clone --depth 1 --branch v9.2.2 https://github.com/lvgl/lvgl.git third_party/lvgl; \
	else \
		echo "third_party/lvgl already present."; \
	fi

$(TARGET): $(FW_OBJS) $(LVGL_OBJS) $(HOST_OBJS)
	@mkdir -p $(dir $@)
	$(OBJC) $^ -o $@ $(LDFLAGS)
	@echo "Built $(TARGET) ($(BOARD))"

$(BUILD)/obj/firmware/%.o: firmware/%.c firmware/lv_conf.h firmware/board_config.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/obj/third_party/%.o: third_party/%.c firmware/lv_conf.h
	@mkdir -p $(dir $@)
	$(CC) -std=c11 -O2 -w $(INCLUDES) $(DEFINES) -c $< -o $@

$(BUILD)/obj/targets/macos/%.o: targets/macos/%.c firmware/lv_conf.h firmware/board_config.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/obj/targets/macos/%.o: targets/macos/%.m firmware/lv_conf.h firmware/board_config.h
	@mkdir -p $(dir $@)
	$(OBJC) $(OBJCFLAGS) -c $< -o $@

run: $(TARGET)
	./$(TARGET)

snapshot: $(TARGET)
	./$(TARGET) --snapshot snapshots

# ============================================================================
# WebAssembly (Browser) Build via Emscripten
# ============================================================================
EMCC ?= $(shell which emcc 2>/dev/null || echo $(HOME)/.emsdk/upstream/emscripten/emcc)
WEB_BUILD := $(BUILD)/web_obj
WEB_DIST  := targets/web/dist
WEB_WASM_JS := $(WEB_DIST)/charm.js

WEB_CFLAGS := -std=c11 -O3 -flto -Wall -Wextra -Wno-unused-parameter $(INCLUDES) $(DEFINES)
WEB_LVGL_CFLAGS := -std=c11 -O3 -flto -w $(INCLUDES) $(DEFINES)

WEB_FW_OBJS   := $(patsubst %.c,$(WEB_BUILD)/%.o,$(FW_SRCS))
WEB_LVGL_OBJS := $(patsubst %.c,$(WEB_BUILD)/%.o,$(LVGL_SRCS))
WEB_HOST_OBJ  := $(WEB_BUILD)/targets/web/main_web.o

WEB_EXPORTS := _web_init,_web_tick,_web_get_fb_ptr,_web_get_width,_web_get_height,_web_get_corner_radius,_web_set_touch,_web_set_button,_web_trigger_event,_web_get_state,_web_toggle_charging,_web_set_mic_muted,_web_toggle_mic_mute,_web_toggle_echo,_web_consume_haptic,_web_get_mic_in_ptr,_web_get_io_chunk_max,_web_push_mic_pcm,_web_get_spk_out_ptr,_web_drain_spk_pcm,_web_get_audio_telemetry

$(WEB_BUILD)/firmware/%.o: firmware/%.c firmware/lv_conf.h firmware/board_config.h
	@mkdir -p $(dir $@)
	$(EMCC) $(WEB_CFLAGS) -c $< -o $@

$(WEB_BUILD)/third_party/%.o: third_party/%.c firmware/lv_conf.h
	@mkdir -p $(dir $@)
	$(EMCC) $(WEB_LVGL_CFLAGS) -c $< -o $@

$(WEB_BUILD)/targets/web/%.o: targets/web/%.c firmware/lv_conf.h firmware/board_config.h
	@mkdir -p $(dir $@)
	$(EMCC) $(WEB_CFLAGS) -c $< -o $@

$(WEB_WASM_JS): $(WEB_FW_OBJS) $(WEB_LVGL_OBJS) $(WEB_HOST_OBJ)
	@mkdir -p $(WEB_DIST)
	$(EMCC) $^ -o $@ \
		-O3 -flto \
		-sSTRICT \
		-sEXPORT_ES6 \
		-sENVIRONMENT=web \
		-sALLOW_MEMORY_GROWTH \
		-sSTACK_SIZE=262144 \
		-sEXPORTED_FUNCTIONS=$(WEB_EXPORTS) \
		-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP16
	@cp targets/web/index.html targets/web/charm_web.js $(WEB_DIST)/
	@mkdir -p $(WEB_DIST)/assets
	@cp -R targets/web/assets/. $(WEB_DIST)/assets/
	@echo "Built browser WASM bundle in $(WEB_DIST)/ ($(BOARD))"

web: $(WEB_WASM_JS)

serve-web: web
	@echo "Serving Muse Charm Web Emulator at http://localhost:8080"
	python3 -m http.server 8080 --directory $(WEB_DIST)

clean:
	rm -rf $(BUILD) snapshots $(WEB_DIST)
