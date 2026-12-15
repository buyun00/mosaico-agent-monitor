cmake_minimum_required(VERSION 3.16)
set(IDF_TARGET esp32s31)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(summon-mosaico VERSION 1.1.2)
# Raw (non-LVGL) display.h exports the touch type to all BSP clients.
idf_component_get_property(bsp_lib esp-mosaico-bsp COMPONENT_LIB)
target_link_libraries(${bsp_lib} PUBLIC idf::espressif__esp_lcd_touch)
