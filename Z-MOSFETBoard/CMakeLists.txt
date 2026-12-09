cmake_minimum_required(VERSION 3.20.0)

if(NOT BOARD)
  set(BOARD esp32_devkitc/esp32/procpu)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
endif()

find_package(Zephyr 4.5.0 EXACT REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(cct_led_strip LANGUAGES C)
target_include_directories(app PRIVATE include)
target_sources(app PRIVATE src/main.c src/status_display.c src/status_led.c src/strip_control.c src/strip_hardware.c
                           src/strip_web.c src/topic_storage.c)
zephyr_linker_sources(SECTIONS sections-rom.ld)
zephyr_linker_section(NAME http_resource_desc_stripWebService KVMA RAM_REGION GROUP RODATA_REGION)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
