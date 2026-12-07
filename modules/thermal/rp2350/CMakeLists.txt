# The thermal camera module's firmware (docs/thermal.md): a Seeed XIAO RP2350 reads the
# MLX90640 through Melexis's library (third_party/mlx90640-library, Apache-2.0) and speaks
# the link (modules/thermal/src/thermod.c) to the PDA over its UART.
#
#   cmake -S modules/thermal/rp2350 -B build-thermal -G Ninja && cmake --build build-thermal
#
# Uses the repo's pinned pico-sdk; picotool from the firmware's build if it is there.
cmake_minimum_required(VERSION 3.13)

get_filename_component(PDA_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD seeed_xiao_rp2350)
endif()
if(NOT DEFINED PICO_SDK_PATH AND NOT DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH ${PDA_ROOT}/third_party/pico-sdk)
endif()
if(NOT DEFINED picotool_DIR AND EXISTS ${PDA_ROOT}/build/_deps/picotool/picotoolConfig.cmake)
    set(picotool_DIR ${PDA_ROOT}/build/_deps/picotool)
endif()

include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(thermal_module C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

set(MLX ${PDA_ROOT}/third_party/mlx90640-library)
add_executable(thermal_module
    main.c
    mlx_i2c.c
    ${CMAKE_CURRENT_LIST_DIR}/../src/thermod.c
    ${PDA_ROOT}/firmware/os/therm_proto.c
    ${PDA_ROOT}/firmware/os/cam_proto.c
    ${MLX}/functions/MLX90640_API.c)
target_include_directories(thermal_module PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../src ${PDA_ROOT}/firmware ${MLX}/headers)
target_compile_options(thermal_module PRIVATE -Wall -Wextra -Wno-unused-parameter)
# Melexis's code is theirs: built as it is, its warnings not ours.
set_source_files_properties(${MLX}/functions/MLX90640_API.c PROPERTIES COMPILE_OPTIONS
    "-Wno-all;-Wno-extra;-Wno-sign-compare;-Wno-unused-variable;-Wno-unused-but-set-variable")
target_link_libraries(thermal_module PRIVATE pico_stdlib hardware_i2c hardware_uart)
pico_enable_stdio_uart(thermal_module 0) # the UART is the PDA's link
pico_enable_stdio_usb(thermal_module 1)  # a log on USB while developing
pico_add_extra_outputs(thermal_module)
