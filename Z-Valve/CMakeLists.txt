cmake_minimum_required(VERSION 3.20.0)

set(SUPPORTED_MOTOR_CONTROLLERS VICTOR_SPX TALON_SRX JAGUAR_GREY VICTOR_888 VICTOR_884)
if(NOT BOARD)
  set(BOARD esp32_devkitc/esp32/procpu)
endif()
if(NOT BOARD STREQUAL "esp32_devkitc/esp32/procpu")
  message(FATAL_ERROR "Z-Valve requires esp32_devkitc/esp32/procpu")
endif()
set(MOTOR_CONTROLLER "VICTOR_888")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  set(LOCAL_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LOCAL_CONF_FILE}")
  file(STRINGS "${LOCAL_CONF_FILE}" MOTOR_CONTROLLER_CONFIG
    REGEX "^CONFIG_APP_MOTOR_CONTROLLER=")
  list(LENGTH MOTOR_CONTROLLER_CONFIG MOTOR_CONTROLLER_CONFIG_COUNT)
  if(MOTOR_CONTROLLER_CONFIG_COUNT GREATER 1)
    message(FATAL_ERROR "local.conf must set CONFIG_APP_MOTOR_CONTROLLER at most once")
  elseif(MOTOR_CONTROLLER_CONFIG_COUNT EQUAL 1)
    list(GET MOTOR_CONTROLLER_CONFIG 0 MOTOR_CONTROLLER_CONFIG_LINE)
    if(NOT MOTOR_CONTROLLER_CONFIG_LINE MATCHES
        "^CONFIG_APP_MOTOR_CONTROLLER=\"([A-Z0-9_]+)\"$")
      message(FATAL_ERROR
        "Set CONFIG_APP_MOTOR_CONTROLLER in local.conf to one quoted supported controller name")
    endif()
    set(MOTOR_CONTROLLER "${CMAKE_MATCH_1}")
  endif()
  list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
endif()
if(NOT MOTOR_CONTROLLER IN_LIST SUPPORTED_MOTOR_CONTROLLERS)
  message(FATAL_ERROR
    "Unsupported CONFIG_APP_MOTOR_CONTROLLER='${MOTOR_CONTROLLER}'. Choose one of: ${SUPPORTED_MOTOR_CONTROLLERS}")
endif()

set(DTC_OVERLAY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/esp32_frc_pwm.overlay")
list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/esp32.conf")

find_package(Zephyr 4.5.0 EXACT REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(z_valve LANGUAGES C CXX)
target_include_directories(app PRIVATE include)
target_compile_definitions(app PRIVATE MOTOR_CONTROLLER=MOTOR_CONTROLLER_${MOTOR_CONTROLLER})
target_sources(app PRIVATE
  src/main.cpp
  src/valve_hardware.cpp
  src/network.cpp
  src/status_display.cpp)
