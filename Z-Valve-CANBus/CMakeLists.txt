cmake_minimum_required(VERSION 3.20.0)

if(NOT BOARD)
  set(BOARD esp32_devkitc/esp32/procpu)
endif()
if(NOT BOARD STREQUAL "esp32_devkitc/esp32/procpu")
  message(FATAL_ERROR "Z-Valve-CANBus requires esp32_devkitc/esp32/procpu")
endif()
set(DTC_OVERLAY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/esp32_can.overlay")
list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/esp32.conf")
file(GLOB LOCAL_CONF_FILE CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
if(LOCAL_CONF_FILE)
  list(APPEND EXTRA_CONF_FILE "${LOCAL_CONF_FILE}")
endif()

find_package(Zephyr 4.5.0 EXACT REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(z_valve_canbus LANGUAGES C CXX)
set(SUPPORTED_MOTOR_CONTROLLERS VICTOR_SPX TALON_SRX DMC60C)
if(NOT CONFIG_APP_MOTOR_CONTROLLER IN_LIST SUPPORTED_MOTOR_CONTROLLERS)
  message(FATAL_ERROR
    "Unsupported CAN controller '${CONFIG_APP_MOTOR_CONTROLLER}'. Choose: ${SUPPORTED_MOTOR_CONTROLLERS}. Jaguars are intentionally omitted due to firmware/watchdog concerns; see CAN-Interface.md.")
endif()
target_include_directories(app PRIVATE include)
target_compile_definitions(app PRIVATE
  MOTOR_CONTROLLER=MOTOR_CONTROLLER_${CONFIG_APP_MOTOR_CONTROLLER}
  MOTOR_SPEED_PERMILLE=${CONFIG_APP_MOTOR_SPEED_PERMILLE})
target_sources(app PRIVATE src/main.cpp src/valve_hardware.cpp src/network.cpp src/status_display.cpp)
