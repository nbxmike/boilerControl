cmake_minimum_required(VERSION 3.20.0)

if(NOT BOARD)
  set(BOARD esp32_devkitc/esp32/procpu)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
endif()

# Zephyr's CMake macros require normalized paths even when Windows callers
# supply WEST_PYTHON with native separators.
if(WEST_PYTHON)
  file(TO_CMAKE_PATH "${WEST_PYTHON}" WEST_PYTHON)
elseif(DEFINED ENV{WEST_PYTHON})
  file(TO_CMAKE_PATH "$ENV{WEST_PYTHON}" WEST_PYTHON)
endif()

# Do not let a broken executable earlier on PATH mask another working DTC.
if(WIN32 AND NOT DTC)
  execute_process(
    COMMAND where.exe dtc.exe
    OUTPUT_VARIABLE dtc_candidates
    ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE dtc_where_result
  )
  if(dtc_where_result EQUAL 0)
    string(REPLACE "\r\n" "\n" dtc_candidates "${dtc_candidates}")
    string(REPLACE "\n" ";" dtc_candidates "${dtc_candidates}")
    foreach(dtc_candidate IN LISTS dtc_candidates)
      if(EXISTS "${dtc_candidate}")
        execute_process(
          COMMAND "${dtc_candidate}" --version
          RESULT_VARIABLE dtc_test_result
          OUTPUT_QUIET
          ERROR_QUIET
        )
        if(dtc_test_result EQUAL 0)
          set(DTC "${dtc_candidate}" CACHE FILEPATH "Working device tree compiler")
          break()
        endif()
      endif()
    endforeach()
  endif()
endif()
find_package(Zephyr 4.5.0 EXACT REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(cct_led_strip LANGUAGES C)
target_include_directories(app PRIVATE include)
target_sources(app PRIVATE src/main.c src/status_display.c src/status_led.c src/strip_control.c src/strip_hardware.c
                           src/strip_light.c src/strip_web.c src/topic_storage.c)
zephyr_linker_sources(SECTIONS sections-rom.ld)
zephyr_linker_section(NAME http_resource_desc_stripWebService KVMA RAM_REGION GROUP RODATA_REGION)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
