cmake_minimum_required(VERSION 3.20.0)

if(NOT BOARD)
  set(BOARD esp32s3_devkitc/esp32s3/procpu)
endif()
if(NOT BOARD STREQUAL "esp32s3_devkitc/esp32s3/procpu")
  message(FATAL_ERROR "Z-Valve-BTS7960 requires esp32s3_devkitc/esp32s3/procpu (N16R8)")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
endif()
set(DTC_OVERLAY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/bts7960.overlay")
list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/esp32s3.conf")

find_package(Zephyr 4.5.0 EXACT REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(z_valve_bts7960 LANGUAGES C CXX)
target_include_directories(app PRIVATE include)
target_sources(app PRIVATE
  src/main.cpp
  src/valve_hardware.cpp
  src/network.cpp
  src/status_display.cpp)
