cmake_minimum_required(VERSION 3.16)

# Include shared LVGL v9.2 from ../../third_party/lvgl as an ESP-IDF component
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../third_party")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(muse_charm_esp32)
