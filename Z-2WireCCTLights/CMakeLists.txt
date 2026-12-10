cmake_minimum_required(VERSION 3.20.0)

if(NOT BOARD)
  set(BOARD esp32_devkitc/esp32/procpu)
endif()
file(GLOB local_config CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/local.conf")
if(local_config)
  list(APPEND EXTRA_CONF_FILE "${local_config}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${local_config}")
endif()

# Zephyr's CMake macros require normalized paths even when Windows callers
# supply WEST_PYTHON with native separators.
if(WEST_PYTHON)
  file(TO_CMAKE_PATH "${WEST_PYTHON}" WEST_PYTHON)
elseif(DEFINED ENV{WEST_PYTHON})
  file(TO_CMAKE_PATH "$ENV{WEST_PYTHON}" WEST_PYTHON)
endif()
find_package(Zephyr 4.5.0 EXACT REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(two_wire_cct_lights LANGUAGES C)
target_include_directories(app PRIVATE include)
target_sources(app PRIVATE src/main.c src/status_display.c src/strip_control.c src/strip_hardware.c
                           src/strip_web.c src/topic_storage.c)
zephyr_linker_sources(SECTIONS sections-rom.ld)
zephyr_linker_section(NAME http_resource_desc_stripWebService KVMA RAM_REGION GROUP RODATA_REGION)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
