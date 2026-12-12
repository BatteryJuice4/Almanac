cmake_minimum_required(VERSION 3.13)

# Default board: the Pimoroni Pico Plus 2 W (RP2350B, 16 MB flash, 8 MB PSRAM, RM2 radio),
# the test board and the Rev 0 module. Rev 1 will get its own board header. Every board
# needs PSRAM (checked below).
if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD pimoroni_pico_plus2_w_rp2350)
endif()

get_filename_component(PDA_ROOT ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

# Pinned submodules (see third_party/). Environment variables still win if set.
if(NOT DEFINED PICO_SDK_PATH AND NOT DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH ${PDA_ROOT}/third_party/pico-sdk)
endif()
if(NOT DEFINED FREERTOS_KERNEL_PATH AND NOT DEFINED ENV{FREERTOS_KERNEL_PATH})
    set(FREERTOS_KERNEL_PATH ${PDA_ROOT}/third_party/FreeRTOS-Kernel)
endif()

include(pico_sdk_import.cmake)
include(FreeRTOS_Kernel_import.cmake)

project(pda C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

pico_sdk_init()

include(${CMAKE_CURRENT_LIST_DIR}/shared.cmake)

execute_process(COMMAND git -C ${PDA_ROOT} describe --always --dirty
                OUTPUT_VARIABLE PDA_GIT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET)
if(NOT PDA_GIT_VERSION)
    set(PDA_GIT_VERSION "unknown")
endif()

add_executable(pda
    ${PDA_SHARED_SOURCES}
    board/main.c
    os/words_builtin.c  # the built-in English word list (assets/words/en.words)
    board/hal_pico.c
    drivers/no_parts.c  # no built-in GPS, modem...: those come as modules
    board/native_pico.c
    board/board_probe.c
    board/pwr_pstate.c
    board/power_off_pico.c
    board/console.c
    board/fs_lfs.c
    board/sd_pico.c
    board/usb_pico.c
    board/ir_pico.c
    board/irda_pico.c
    board/wifi_pico.c
    board/net_pico.c
    board/net_tls.c
    ${PDA_ROOT}/assets/gen/ca_roots.c  # trusted TLS roots (tools/mkcaroots.py)
    board/bt_pico.c
    board/exp_pico.c
    board/nfc_pico.c
    board/lcd_pico.c
    board/rtc_pico.c
    board/i2c_pico.c
    board/touch_pico.c
    board/keypad_pico.c
    board/power_pico.c
    board/light_pico.c
    # NFC front-end driver, vendored as a submodule (board/nfc_pico.c will use it once pins exist)
    ${PDA_ROOT}/third_party/st25r3916b-driver/src/st25r3916.c
    # Sharp memory LCD driver, vendored as a submodule (board/lcd_pico.c)
    ${PDA_ROOT}/third_party/sharp-memory-lcd-driver/src/mip_lcd.c
    # RV-3032-C7 RTC driver, vendored as a submodule (board/rtc_pico.c)
    ${PDA_ROOT}/third_party/rv3032-driver/src/rv3032.c
    # TSC2007 touch driver, vendored as a submodule (board/touch_pico.c)
    ${PDA_ROOT}/third_party/tsc2007-driver/src/tsc2007.c
    # TCA8418 keypad driver, vendored as a submodule (board/keypad_pico.c)
    ${PDA_ROOT}/third_party/tca8418-driver/src/tca8418.c
    ${PDA_ROOT}/third_party/littlefs/lfs.c
    ${PDA_ROOT}/third_party/littlefs/lfs_util.c
)
set_source_files_properties(os/words_builtin.c PROPERTIES
    COMPILE_DEFINITIONS PDA_WORDS_EN="${PDA_ROOT}/assets/words/en.words"
    OBJECT_DEPENDS ${PDA_ROOT}/assets/words/en.words)
# The Terminal's SSH: libssh2 on the SDK's mbedTLS (firmware/libssh2.cmake).
include(${CMAKE_CURRENT_LIST_DIR}/libssh2.cmake)
target_sources(pda PRIVATE ${PDA_LIBSSH2_SOURCES})
set_source_files_properties(${PDA_LIBSSH2_SOURCES} PROPERTIES
    COMPILE_DEFINITIONS "${PDA_LIBSSH2_DEFINITIONS}" COMPILE_OPTIONS "-w")

target_include_directories(pda PRIVATE
    ${PDA_SHARED_INCLUDE_DIRS}
    ${CMAKE_CURRENT_LIST_DIR}/board
    ${CMAKE_CURRENT_LIST_DIR}/board/usb   # tusb_config.h
    ${CMAKE_CURRENT_LIST_DIR}/board/net   # lwipopts.h, mbedtls_config.h
    ${PDA_ROOT}/assets/gen                # ca_roots.h
    ${CMAKE_CURRENT_LIST_DIR}/board/bt    # btstack_config.h
    ${PDA_ROOT}/third_party/littlefs
    ${PDA_ROOT}/third_party/st25r3916b-driver/include  # st25r3916.h / st25r3916_regs.h
    ${PDA_ROOT}/third_party/sharp-memory-lcd-driver/include  # mip_lcd.h
    ${PDA_ROOT}/third_party/rv3032-driver/include  # rv3032.h
    ${PDA_ROOT}/third_party/tsc2007-driver/include  # tsc2007.h
    ${PDA_ROOT}/third_party/tca8418-driver/include  # tca8418.h
    ${PDA_LIBSSH2_INCLUDE_DIRS}                     # libssh2.h, libssh2_config.h
)

target_compile_definitions(pda PRIVATE
    ${PDA_SHARED_DEFINITIONS}
    PDA_HAVE_SSH=1       # apps/terminal/term_ssh.c
    PDA_VERSION="${PDA_GIT_VERSION}"
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE=1     # picotool -f can reboot us
    PICO_ENABLE_USB_RESET_VIA_BAUD_RATE=1            # 1200-baud touch -> BOOTSEL
    PICO_USB_RESET_SUPPORT_MS_OS_20_DESCRIPTOR=1     # driverless reset interface on Windows
    PICO_USB_RESET_MS_OS_20_DESCRIPTOR_ITF=2         # its interface number (usb_pico.c)
    PICO_USB_RESET_INCLUDE_DEFAULT_APP_DRIVER_CB=1
    # Flash layout from the top: LittleFS (1 MB), BTstack's pairing keys (8 KB), firmware.
    # The SDK would put the keys inside the LittleFS area (bt_pico.c).
    PDA_FS_SIZE=0x100000u
    "PICO_FLASH_BANK_STORAGE_OFFSET=(PICO_FLASH_SIZE_BYTES-PDA_FS_SIZE-PICO_FLASH_BANK_TOTAL_SIZE)"
    LFS_NO_MALLOC        # littlefs: every buffer is static (fs_lfs.c)
    LFS_NO_DEBUG
)
set_source_files_properties(
    ${PDA_ROOT}/third_party/littlefs/lfs.c ${PDA_ROOT}/third_party/littlefs/lfs_util.c
    PROPERTIES COMPILE_OPTIONS "-Wno-unused-function")
target_compile_options(pda PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)

target_link_libraries(pda PRIVATE
    pico_stdlib
    pico_multicore
    pico_low_power
    pico_aon_timer
    hardware_i2c
    hardware_adc        # battery divider, brightness wheel (board/power_pico.c)
    hardware_pwm        # front light (board/light_pico.c)
    hardware_spi
    hardware_uart
    hardware_pio
    hardware_dma
    hardware_flash
    pico_flash
    hardware_powman
    FreeRTOS-Kernel-Heap4
    tinyusb_device      # USB runs in our own task (board/usb_pico.c)
    pico_usb_reset
    pico_unique_id
    pico_rand                          # hal_random() (password salt)
    pico_cyw43_arch_lwip_sys_freertos  # Wi-Fi (board/wifi_pico.c)
    pico_lwip_sntp
    pico_mbedtls                       # TLS for hal_net_* (board/net_pico.c)
    pico_btstack_ble                   # Bluetooth LE (board/bt_pico.c)
    pico_btstack_cyw43
)
pico_btstack_make_gatt_header(pda PRIVATE ${CMAKE_CURRENT_LIST_DIR}/board/bt/pda_beam.gatt)

# PSRAM is required (the board header sets PICO_PSRAM_SIZE_BYTES). The SDK sets the chip
# up at boot (hardware_psram); reading its ID first means a missing or dead chip is
# reported instead of faulting. The big buffers live there (hal_pico.c,
# usb/tusb_config.h): app heap and Lua arena 2 MB each, framebuffer save area, USB MSC
# buffer.
if(NOT PICO_PSRAM_SIZE_BYTES)
    message(FATAL_ERROR "PICO_BOARD=${PICO_BOARD} has no PSRAM; Almanac needs it "
                        "(use pimoroni_pico_plus2_w_rp2350, the default)")
endif()
target_compile_definitions(pda PRIVATE PICO_AUTO_DETECT_PSRAM_SIZE=1)
# How much PSRAM the build lays out (hal/psram_sizes.h; user, 2026-12-08): 8 for the
# Pico Plus 2 W and Rev 0, 16 for Rev 1. A 16 MB build on an 8 MB chip finds the areas
# past 8 MB missing at boot and goes without them (hal_pico.c psram_ok).
set(PDA_PSRAM_MB 8 CACHE STRING "PSRAM the build lays out: 8 or 16 (MB)")
set_property(CACHE PDA_PSRAM_MB PROPERTY STRINGS 8 16)
if(PDA_PSRAM_MB EQUAL 16)
    pico_override_psram_size(pda 16777216)
elseif(NOT PDA_PSRAM_MB EQUAL 8)
    message(FATAL_ERROR "PDA_PSRAM_MB must be 8 or 16")
endif()
target_compile_definitions(pda PRIVATE PDA_PSRAM_MB=${PDA_PSRAM_MB})
target_link_libraries(pda PRIVATE hardware_psram)
# Only the MSC class driver puts its endpoint buffer in PSRAM (tusb_config.h); the
# console's buffers stay in SRAM so the serial port works even if PSRAM fails.
set_source_files_properties(${PICO_TINYUSB_PATH}/src/class/msc/msc_device.c
    PROPERTIES COMPILE_DEFINITIONS PDA_TUSB_MSC_IN_PSRAM=1)

pico_generate_pio_header(pda ${CMAKE_CURRENT_LIST_DIR}/board/ir.pio)
pico_generate_pio_header(pda ${CMAKE_CURRENT_LIST_DIR}/board/irda.pio)
pico_generate_pio_header(pda ${CMAKE_CURRENT_LIST_DIR}/board/lcd.pio)
# The Sharp panel is write-only, so it cannot be detected: say when one is wired up
# (board/lcd_pico.c). Off: no display, serial-only test mode, the pins left alone.
option(PDA_LCD_FITTED "A Sharp LS044Q7DH01 is connected (PIN_LCD_* in pins.h)" OFF)
if(PDA_LCD_FITTED)
    target_compile_definitions(pda PRIVATE PDA_LCD_FITTED=1)
endif()
pico_enable_stdio_usb(pda 0) # board/usb_pico.c has its own CDC stdio driver
pico_enable_stdio_uart(pda 0)
pico_set_program_name(pda "Almanac")
pico_set_program_version(pda "${PDA_GIT_VERSION}")
pico_add_extra_outputs(pda)

# Report flash/RAM usage after every build (CLAUDE.md §6 rule 8).
get_filename_component(PDA_TOOLCHAIN_DIR ${CMAKE_C_COMPILER} DIRECTORY)
find_program(PDA_SIZE arm-none-eabi-size HINTS ${PDA_TOOLCHAIN_DIR} REQUIRED)
add_custom_command(TARGET pda POST_BUILD
    COMMAND ${PDA_SIZE} --format=berkeley $<TARGET_FILE:pda>
    COMMENT "Firmware size (text = flash, data+bss = SRAM):")
