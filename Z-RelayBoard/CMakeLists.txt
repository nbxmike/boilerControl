cmake_minimum_required(VERSION 3.20.0)

if(NOT BOARD)
  set(BOARD esp32_devkitc/esp32/procpu)
endif()
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  message(FATAL_ERROR "Copy local.conf.example to local.conf and configure credentials")
endif()
list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")

if(DEFINED Python3_EXECUTABLE)
  file(TO_CMAKE_PATH "${Python3_EXECUTABLE}" Python3_EXECUTABLE)
endif()

find_package(Zephyr 4.5.0 REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(es32a08_thermostat_router LANGUAGES C)
target_include_directories(app PRIVATE include)
target_sources(app PRIVATE src/main.c src/network.c src/router.c src/display.c src/status_display.c)
