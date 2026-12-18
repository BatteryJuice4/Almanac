# port.cmake — the RP2350 port: its files and the SDK's libraries, added to the target `pda`.
pico_sdk_init()
set(RP ${CMAKE_CURRENT_LIST_DIR})

target_sources(pda PRIVATE ${RP}/main.c ${RP}/port.c ${RP}/i2c.c ${RP}/sout.c ${RP}/i2s.c ${RP}/pstate.c
    ${RP}/console_rp2350.c ${RP}/fwslot.c)
target_compile_definitions(pda PRIVATE
    # Every driver with an interrupt of its own takes one (both cores together): pins, the
    # display's DMA, infrared (up to 4 PIO lines), the radio. The SDK's 4 is too few, and it
    # stops with an assert on the one too many.
    PICO_MAX_SHARED_IRQ_HANDLERS=12u
    # Flash layout from the top: LittleFS (1 MB), BTstack's pairing keys (8 KB), then the two
    # firmware slots of partitions.json, 7672 KB each, and its partition table (8 KB) at the
    # bottom (docs/firmware-update.md). The SDK would put the keys inside the LittleFS area
    # (radio_bt.c).
    PDA_FS_SIZE=0x100000u
    "PICO_FLASH_BANK_STORAGE_OFFSET=(PICO_FLASH_SIZE_BYTES-PDA_FS_SIZE-PICO_FLASH_BANK_TOTAL_SIZE)"
)
# Updates over Wi-Fi (fwslot.c): every image is "try before you buy", so a new one that doesn't
# start well is left for the old one, and its version (1.BUILD) makes the newer one the boot
# ROM's choice once kept.
target_compile_definitions(pda PRIVATE PICO_CRT0_IMAGE_TYPE_TBYB=1
    PICO_CRT0_VERSION_MAJOR=1 PICO_CRT0_VERSION_MINOR=${PDA_BUILD})
if(PDA_BUILD GREATER 65535)
    message(FATAL_ERROR "PDA_BUILD ${PDA_BUILD} no longer fits the image's 16-bit minor version")
endif()
target_link_libraries(pda PRIVATE
    boot_picobin_headers
    boot_picoboot_headers
    pico_stdlib
    pico_multicore
    pico_low_power
    pico_aon_timer
    pico_flash
    pico_rand                          # port_random()
    hardware_adc
    hardware_dma
    hardware_flash
    hardware_i2c
    hardware_pio
    hardware_powman
    hardware_psram
    hardware_pwm
    hardware_spi
    hardware_uart
    FreeRTOS-Kernel-Heap4
)
pico_generate_pio_header(pda ${RP}/serial_out.pio)
pico_generate_pio_header(pda ${RP}/ir.pio)
pico_generate_pio_header(pda ${RP}/irda.pio)
pico_generate_pio_header(pda ${RP}/i2s_out.pio)

if("usb" IN_LIST PDA_DEVICE_GIVEN)
    target_include_directories(pda PRIVATE ${RP}/usb) # tusb_config.h
    target_link_libraries(pda PRIVATE
        tinyusb_device                 # USB runs in our own task (usb.c)
        pico_usb_reset
        pico_unique_id)
    target_compile_definitions(pda PRIVATE
        PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
        PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE=1 # picotool -f can reboot us
        PICO_ENABLE_USB_RESET_VIA_BAUD_RATE=1        # 1200-baud touch -> BOOTSEL
        PICO_USB_RESET_SUPPORT_MS_OS_20_DESCRIPTOR=1 # driverless reset interface on Windows
        PICO_USB_RESET_MS_OS_20_DESCRIPTOR_ITF=2     # its interface number (usb.c)
        PICO_USB_RESET_INCLUDE_DEFAULT_APP_DRIVER_CB=1)
    # Only the MSC class driver puts its endpoint buffer in PSRAM (tusb_config.h); the
    # console's buffers stay in SRAM so the serial port works even if PSRAM fails.
    set_source_files_properties(${PICO_TINYUSB_PATH}/src/class/msc/msc_device.c
        PROPERTIES COMPILE_DEFINITIONS PDA_TUSB_MSC_IN_PSRAM=1)
    pico_enable_stdio_uart(pda 0)
else()
    pico_enable_stdio_uart(pda 1) # the console on the board's default UART
endif()
pico_enable_stdio_usb(pda 0) # usb.c has its own CDC stdio driver

if("wifi" IN_LIST PDA_DEVICE_GIVEN)
    target_link_libraries(pda PRIVATE
        pico_cyw43_arch_lwip_sys_freertos  # Wi-Fi (radio_wifi.c)
        pico_lwip_sntp
        pico_lwip_mdns                    # Wi-Fi sync announced (radio_net.c)
        pico_mbedtls                       # TLS for hal_net_* (radio_net.c)
        pico_btstack_ble                   # Bluetooth LE (radio_bt.c)
        pico_btstack_classic               # headphones: A2DP, AVRCP (radio_a2dp.c)
        pico_btstack_sbc_encoder
        pico_btstack_cyw43)
    pico_btstack_make_gatt_header(pda PRIVATE ${RP}/bt/pda_beam.gatt)
    # The Terminal's SSH: libssh2 on the SDK's mbedTLS (firmware/libssh2.cmake).
    include(${CMAKE_CURRENT_LIST_DIR}/../../libssh2.cmake)
    target_sources(pda PRIVATE ${PDA_LIBSSH2_SOURCES})
    set_source_files_properties(${PDA_LIBSSH2_SOURCES} PROPERTIES
        COMPILE_DEFINITIONS "${PDA_LIBSSH2_DEFINITIONS}" COMPILE_OPTIONS "-w")
    target_include_directories(pda PRIVATE ${PDA_LIBSSH2_INCLUDE_DIRS})
    target_compile_definitions(pda PRIVATE PDA_HAVE_SSH=1) # apps/terminal/term_ssh.c
endif()

# PSRAM is required (the board file sets PICO_PSRAM_SIZE_BYTES). The SDK sets the chip up at
# boot (hardware_psram); reading its ID first means a missing or dead chip is reported
# instead of faulting. A 16 MB build on an 8 MB chip finds the areas past 8 MB missing at
# boot and goes without them (port_big_ok).
if(NOT PICO_PSRAM_SIZE_BYTES)
    message(FATAL_ERROR "PICO_BOARD=${PICO_BOARD} has no PSRAM; Almanac needs it "
                        "(for example pimoroni_pico_plus2_w_rp2350)")
endif()
target_compile_definitions(pda PRIVATE PICO_AUTO_DETECT_PSRAM_SIZE=1)
if(PDA_PSRAM_MB EQUAL 16)
    pico_override_psram_size(pda 16777216)
endif()

pico_set_program_name(pda "Almanac")
pico_set_program_version(pda "${PDA_GIT_VERSION}")
pico_add_extra_outputs(pda)

# Report flash/RAM usage after every build (CLAUDE.md §6 rule 8).
get_filename_component(PDA_TOOLCHAIN_DIR ${CMAKE_C_COMPILER} DIRECTORY)
find_program(PDA_SIZE arm-none-eabi-size HINTS ${PDA_TOOLCHAIN_DIR} REQUIRED)
add_custom_command(TARGET pda POST_BUILD
    COMMAND ${PDA_SIZE} --format=berkeley $<TARGET_FILE:pda>
    COMMENT "Firmware size (text = flash, data+bss = SRAM):")
