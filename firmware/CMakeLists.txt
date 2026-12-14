# The firmware. docs/porting.md has the three layers:
#   devices/<name>/  a device: its chip, its parts, its pins   (-DPDA_DEVICE=<name>, or the
#                    full path of a folder kept somewhere else)
#   drivers/         parts, on any chip
#   port/<chip>/     a chip: its SDK (sdk.cmake), its own parts (parts.cmake), its build
#                    (port.cmake)
cmake_minimum_required(VERSION 3.18)

get_filename_component(PDA_ROOT ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
set(PDA_DEVICE rev0 CACHE STRING "The device to build for: a folder in firmware/devices/, or a path")
get_filename_component(PDA_DEVICE_DIR ${PDA_DEVICE} ABSOLUTE
                       BASE_DIR ${CMAKE_CURRENT_LIST_DIR}/devices)
get_filename_component(PDA_DEVICE_NAME ${PDA_DEVICE_DIR} NAME)
if(NOT EXISTS ${PDA_DEVICE_DIR}/device.cmake)
    file(GLOB known RELATIVE ${CMAKE_CURRENT_LIST_DIR}/devices ${CMAKE_CURRENT_LIST_DIR}/devices/*)
    message(FATAL_ERROR "no device ${PDA_DEVICE_DIR}; firmware/devices/ has: ${known}")
endif()
set(PDA_DEVICE_LCD_FITTED OFF)
include(${PDA_DEVICE_DIR}/device.cmake)
set(PDA_PORT_DIR ${CMAKE_CURRENT_LIST_DIR}/port/${PDA_CHIP})
include(${PDA_PORT_DIR}/sdk.cmake)

project(pda C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(${CMAKE_CURRENT_LIST_DIR}/shared.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/parts.cmake)
include(${PDA_PORT_DIR}/parts.cmake OPTIONAL)
pda_device(${PDA_DEVICE_NAME} ${PDA_DEVICE_DIR})

execute_process(COMMAND git -C ${PDA_ROOT} describe --always --dirty
                OUTPUT_VARIABLE PDA_GIT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET)
if(NOT PDA_GIT_VERSION)
    set(PDA_GIT_VERSION "unknown")
endif()

# How much PSRAM the build lays out (hal/psram_sizes.h; user, 2026-12-08).
set(PDA_PSRAM_MB ${PDA_DEVICE_PSRAM_MB} CACHE STRING "PSRAM the build lays out: 8 or 16 (MB)")
set_property(CACHE PDA_PSRAM_MB PROPERTY STRINGS 8 16)
if(NOT PDA_PSRAM_MB MATCHES "^(8|16)$")
    message(FATAL_ERROR "PDA_PSRAM_MB must be 8 or 16")
endif()

add_executable(pda ${PDA_SHARED_SOURCES} ${PDA_DEVICE_SOURCES}
    os/words_builtin.c) # the built-in English word list (assets/words/en.words)
set_source_files_properties(os/words_builtin.c PROPERTIES
    COMPILE_DEFINITIONS "PDA_WORDS_EN=\"${PDA_ROOT}/assets/words/en.words\";PDA_FONT_JA=\"${PDA_ROOT}/assets/fonts/ja/ja.font\""
    OBJECT_DEPENDS "${PDA_ROOT}/assets/words/en.words;${PDA_ROOT}/assets/fonts/ja/ja.font")
target_include_directories(pda PRIVATE ${PDA_PORT_DIR} # port_cfg.h
    ${PDA_SHARED_INCLUDE_DIRS} ${PDA_DEVICE_INCLUDE_DIRS})
target_compile_definitions(pda PRIVATE ${PDA_SHARED_DEFINITIONS} ${PDA_DEVICE_DEFINITIONS}
    PDA_VERSION="${PDA_GIT_VERSION}" PDA_PSRAM_MB=${PDA_PSRAM_MB})
target_compile_options(pda PRIVATE -Wall -Wextra -Wno-unused-parameter
    -Wno-missing-field-initializers)

# The Sharp panel is write-only, so it can't be asked: say when one is connected
# (drivers/lcd_sharp.c). Off: no display, serial-only test mode, the pins left alone. A
# device that always has its display says so itself (device.cmake: PDA_DEVICE_LCD_FITTED ON).
option(PDA_LCD_FITTED "The device's display is connected" ${PDA_DEVICE_LCD_FITTED})
if(PDA_LCD_FITTED)
    target_compile_definitions(pda PRIVATE PDA_LCD_FITTED=1)
endif()

include(${PDA_PORT_DIR}/port.cmake)
