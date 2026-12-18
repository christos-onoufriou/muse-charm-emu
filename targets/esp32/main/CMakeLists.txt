set(FIRMWARE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../firmware")

idf_component_register(
    SRCS
        "main_esp32.c"
        "${FIRMWARE_DIR}/app/charm_audio.c"
        "${FIRMWARE_DIR}/app/charm_state.c"
        "${FIRMWARE_DIR}/app/charm_avatar.c"
        "${FIRMWARE_DIR}/app/charm_fidget.c"
        "${FIRMWARE_DIR}/app/charm_ui.c"
        "${FIRMWARE_DIR}/app/charm_app.c"
    INCLUDE_DIRS
        "."
        "${FIRMWARE_DIR}"
    REQUIRES
        driver
        esp_lcd
        esp_timer
        lvgl
)

target_compile_definitions(${COMPONENT_LIB} PUBLIC
    LV_CONF_INCLUDE_SIMPLE
    CHARM_BOARD_PROFILE=CHARM_BOARD_OLED_240X280
)
