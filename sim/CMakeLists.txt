cmake_minimum_required(VERSION 3.16)
project(pda_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON) # for localtime_r / timegm / getopt_long
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

get_filename_component(PDA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
# The simulator trusts the test key for firmware updates (tests/ui/update.txt); never a device.
if(NOT DEFINED CACHE{PDA_UPDATE_KEY})
    file(STRINGS ${PDA_ROOT}/tests/data/update/test.pub PDA_TEST_UPDATE_KEY LIMIT_COUNT 1)
    set(PDA_UPDATE_KEY "${PDA_TEST_UPDATE_KEY}" CACHE STRING "Public key for firmware updates (64 hex digits)")
endif()
# Fuzz testing (tools/fuzz.sh): everything built with clang's address and undefined-behaviour
# checks and libFuzzer's coverage, in its own build folder; only the fuzz_readers target is built.
option(PDA_FUZZ "Build the fuzz harness (clang only; tools/fuzz.sh)" OFF)
if(PDA_FUZZ)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "PDA_FUZZ needs clang: CC=clang")
    endif()
    string(APPEND CMAKE_C_FLAGS " -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined,fuzzer-no-link")
endif()
include(${PDA_ROOT}/firmware/shared.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/simlib.cmake)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
find_package(Threads REQUIRED)

set(PDA_WARNINGS -Wall -Wextra -Wshadow -Wno-unused-parameter
    -Wno-missing-field-initializers) # widget lists leave trailing fields (anchor) at 0

# Shared code as a library so unit tests can link it too.
add_library(pda_shared STATIC ${PDA_SHARED_SOURCES})
target_include_directories(pda_shared PUBLIC ${PDA_SHARED_INCLUDE_DIRS})
# (An optimized build, for measuring, sees more: deliberately cut texts and the like.)
target_compile_options(pda_shared PRIVATE ${PDA_WARNINGS} $<$<CONFIG:Debug>:-Werror>)
# Host only: format disk images; the simulator's biggest panel (simlib.cmake).
target_compile_definitions(pda_shared PUBLIC ${PDA_SIMLIB_DEFINITIONS})
target_link_libraries(pda_shared PUBLIC m)
target_compile_definitions(pda_shared PUBLIC ${PDA_SHARED_DEFINITIONS})

# The simulated device without a window: the HAL, scripts, the fake radios and modules,
# booting. pda-sim adds the SDL window; pda_simlib lets another program (Almanac Studio)
# embed it (simlib.h).
add_library(pda_simcore STATIC ${PDA_SIMCORE_SOURCES})
target_include_directories(pda_simcore PUBLIC ${PDA_SIMLIB_INCLUDE_DIRS})
target_compile_options(pda_simcore PRIVATE ${PDA_WARNINGS})
target_compile_definitions(pda_simcore PRIVATE PDA_SIM_REF_DIR="${PDA_ROOT}/tests/ui/ref"
    PDA_SIM_ROOT_DIR="${PDA_ROOT}")
target_link_libraries(pda_simcore PUBLIC pda_shared PkgConfig::PNG Threads::Threads
                      ${CMAKE_DL_LIBS})
# Real network connections for Mail (sim/net_sim.c) when OpenSSL is there; without it
# only the fake mail server answers. Never in the firmware.
find_package(OpenSSL)
if(OpenSSL_FOUND)
    target_compile_definitions(pda_simcore PRIVATE PDA_SIM_REAL_NET)
    target_link_libraries(pda_simcore PUBLIC OpenSSL::SSL OpenSSL::Crypto)
endif()

add_executable(pda-sim main.c front_sdl.c)
target_compile_options(pda-sim PRIVATE ${PDA_WARNINGS})
target_compile_definitions(pda-sim PRIVATE PDA_SIM_REF_DIR="${PDA_ROOT}/tests/ui/ref")
target_link_libraries(pda-sim PRIVATE pda_simcore PkgConfig::SDL2)

# The simulator as a library for embedding programs (simlib.h; Almanac Studio).
add_library(pda_simlib STATIC simlib.c debug.c ed25519_sign.c)
target_compile_options(pda_simlib PRIVATE ${PDA_WARNINGS})
target_link_libraries(pda_simlib PUBLIC pda_simcore)
add_executable(test_simlib ${PDA_ROOT}/tests/unit/test_simlib.c)
target_compile_options(test_simlib PRIVATE ${PDA_WARNINGS})
target_link_libraries(test_simlib PRIVATE pda_simlib)

# Native example apps (sdk/examples/*-c.pda): their simulator build, app.so, in the
# example's own folder (git-ignored), so test scripts copy the package as it is.
include(${PDA_ROOT}/sdk/native/pda_app.cmake)
pda_native_app(example_tally_c PACKAGE ${PDA_ROOT}/sdk/examples/tally-c.pda
               ${PDA_ROOT}/sdk/examples/tally-c.pda/src/main.c)
add_dependencies(pda-sim example_tally_c)
# The C template (sdk/templates/c, Almanac Studio's "C" project) must build: into the build
# folder, so the template stays clean. Its %NAME% placeholders are only in strings.
pda_native_app(template_c PACKAGE ${CMAKE_CURRENT_BINARY_DIR}/template-c
               ${PDA_ROOT}/sdk/templates/c/src/main.c)
add_dependencies(pda-sim template_c)

# ---- Tests -------------------------------------------------------------------------------
enable_testing()

# Host unit tests for non-UI logic. Each links pda_shared plus a tiny fake HAL.
add_library(pda_test_hal OBJECT ${PDA_ROOT}/tests/unit/fake_hal.c ${CMAKE_CURRENT_SOURCE_DIR}/fs_posix.c
    ${CMAKE_CURRENT_SOURCE_DIR}/nfc_fake.c ${CMAKE_CURRENT_SOURCE_DIR}/irda_fake.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mail_fake.c ${CMAKE_CURRENT_SOURCE_DIR}/net_sim.c
    ${CMAKE_CURRENT_SOURCE_DIR}/telnet_fake.c ${CMAKE_CURRENT_SOURCE_DIR}/irc_fake.c ${CMAKE_CURRENT_SOURCE_DIR}/ssh_sim.c
    ${CMAKE_CURRENT_SOURCE_DIR}/weather_fake.c ${CMAKE_CURRENT_SOURCE_DIR}/web_fake.c
    ${CMAKE_CURRENT_SOURCE_DIR}/dav_fake.c ${CMAKE_CURRENT_SOURCE_DIR}/linkpc_fake.c)
target_include_directories(pda_test_hal PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pda_test_hal PUBLIC pda_shared)

foreach(t test_dbi_lcd test_ft6x36 test_dac3100 test_evt test_fb test_font test_form test_json test_store test_memo test_dt test_todo test_calc test_vtext test_datebook test_address test_tz test_stroke test_sd test_ir test_beam test_hidkey test_link test_exp test_mesh test_lua_heap test_lua test_priv test_sketch test_expense test_reader test_launcher_db test_addr_index test_dbk_index test_dbindex test_nfc test_st25r3916 test_mip_lcd test_rv3032 test_tsc2007 test_tca8418 test_battery test_light test_irlink test_amalloc test_native_bin test_native_rv test_air test_sht4x test_si4735 test_bme280 test_scd4x test_mime test_mail_store test_mail test_vt test_telnet test_book test_qr test_cam_proto test_jpeg test_net test_nmea test_gpx test_kbd test_audio test_module test_part test_thermal test_fprint test_sms test_cell test_http test_wx test_cammod test_ean test_notify test_powerlog test_crypto test_qrenc test_png test_macro test_cookie test_doc test_clock_timer test_clock_alarm test_tshell test_utf8 test_textcmp test_lang test_words test_bench test_pkgzip test_ed25519 test_store_idx test_appstore test_sounds test_alertsnd test_trash test_backup test_bday test_late test_people test_kana test_kanji test_seal test_media test_fwimg test_battuse test_fieldcheck test_fieldrich test_linksec test_jmorph test_speech_ja test_jreading)
    add_executable(${t} ${PDA_ROOT}/tests/unit/${t}.c)
    target_compile_options(${t} PRIVATE ${PDA_WARNINGS})
    target_link_libraries(${t} PRIVATE pda_test_hal)
    add_test(NAME unit.${t} COMMAND ${t} ${CMAKE_CURRENT_BINARY_DIR}/unit-data/${t})
endforeach()
target_sources(test_sd PRIVATE ${PDA_ROOT}/tests/unit/sd_fake.c) # simulated SD card
target_compile_definitions(test_fwimg PRIVATE PDA_TEST_ROOT="${PDA_ROOT}") # tests/data/update
# The keyboard sled's own code (modules/keyboard/src), as its firmware runs it.
target_sources(test_kbd PRIVATE ${PDA_ROOT}/modules/keyboard/src/sled.c
               ${PDA_ROOT}/modules/keyboard/src/keymap.c)
target_include_directories(test_kbd PRIVATE ${PDA_ROOT}/modules/keyboard/src)
# The audio module's own code (modules/audio/src), as its firmware runs it.
target_sources(test_audio PRIVATE ${PDA_ROOT}/modules/audio/src/audmod.c)
target_include_directories(test_audio PRIVATE ${PDA_ROOT}/modules/audio/src)
# The camera module's own code (modules/camera/src), as its firmware runs it.
target_sources(test_cammod PRIVATE ${PDA_ROOT}/modules/camera/src/cammod.c)
target_include_directories(test_cammod PRIVATE ${PDA_ROOT}/modules/camera/src)
# Its product barcode reader, as the module and the simulator run it.
target_sources(test_ean PRIVATE ${PDA_ROOT}/modules/camera/src/ean.c)
target_include_directories(test_ean PRIVATE ${PDA_ROOT}/modules/camera/src)
target_link_libraries(test_ean PRIVATE m)
# The thermal camera module's own code (modules/thermal/src), as its firmware runs it.
target_sources(test_thermal PRIVATE ${PDA_ROOT}/modules/thermal/src/thermod.c)
target_include_directories(test_thermal PRIVATE ${PDA_ROOT}/modules/thermal/src)
# The simulator's fingerprint reader stands in for the module.
target_sources(test_fprint PRIVATE ${PDA_ROOT}/sim/fprint_fake.c)
target_include_directories(test_fprint PRIVATE ${PDA_ROOT}/sim)
# ... and its cellular modem.
target_sources(test_cell PRIVATE ${PDA_ROOT}/sim/cell_fake.c)
target_include_directories(test_cell PRIVATE ${PDA_ROOT}/sim)
target_include_directories(test_wx PRIVATE ${PDA_ROOT}/sim)
# QR codes read back by an independent decoder: quirc (ISC, the camera module's), test only.
file(GLOB pda_quirc_src ${PDA_ROOT}/third_party/quirc/lib/*.c)
target_sources(test_qrenc PRIVATE ${pda_quirc_src})
target_include_directories(test_qrenc PRIVATE ${PDA_ROOT}/third_party/quirc/lib)
target_compile_definitions(test_qrenc PRIVATE QUIRC_MAX_REGIONS=65534) # big codes have many
set_source_files_properties(${pda_quirc_src} PROPERTIES COMPILE_OPTIONS "-w")
target_compile_definitions(test_native_rv PRIVATE PDA_TEST_ROOT="${PDA_ROOT}")
target_compile_definitions(test_book PRIVATE PDA_TEST_ROOT="${PDA_ROOT}")
target_compile_definitions(test_words PRIVATE PDA_TEST_ROOT="${PDA_ROOT}") # assets/words
target_compile_definitions(test_kanji PRIVATE PDA_TEST_ROOT="${PDA_ROOT}") # tests/unit/ja.kanji
target_compile_definitions(test_jpeg PRIVATE PDA_TEST_ROOT="${PDA_ROOT}") # its test books
target_compile_definitions(test_media PRIVATE PDA_TEST_ROOT="${PDA_ROOT}") # tests/data/media
target_compile_definitions(test_png PRIVATE PDA_TEST_ROOT="${PDA_ROOT}") # its test pictures
# Japanese words against MeCab's (tests/data/ja); runs only with the dictionary: PDA_JA_DIC names a
# ja-JP_dic.bin (tools/getvoices.py), at configure time or when ctest runs
target_compile_definitions(test_jmorph PRIVATE PDA_TEST_ROOT="${PDA_ROOT}")
target_compile_definitions(test_speech_ja PRIVATE PDA_TEST_ROOT="${PDA_ROOT}") # ... and its sound
if(PDA_HTS_FLOAT)
    target_compile_definitions(test_speech_ja PRIVATE PDA_HTS_FLOAT)
endif()
if(DEFINED ENV{PDA_JA_DIC})
    set_tests_properties(unit.test_jmorph unit.test_speech_ja unit.test_jreading PROPERTIES ENVIRONMENT "PDA_JA_DIC=$ENV{PDA_JA_DIC}")
endif()
# The device's TLS client settings (firmware/port/rp2350/net_tls.c, port/rp2350/net/mbedtls_config.h)
# against an OpenSSL server in memory: needs the SDK's mbedtls submodule (tools/bootstrap.sh)
# and OpenSSL; skipped without them.
set(PDA_MBEDTLS ${PDA_ROOT}/third_party/pico-sdk/lib/mbedtls)
if(EXISTS ${PDA_MBEDTLS}/library/ssl_tls.c)
    file(GLOB pda_mbedtls_src ${PDA_MBEDTLS}/library/*.c)
    add_library(pda_mbedtls_host STATIC ${pda_mbedtls_src})
    target_include_directories(pda_mbedtls_host PUBLIC ${PDA_FIRMWARE_DIR}/port/rp2350/net
                               ${PDA_MBEDTLS}/include ${PDA_MBEDTLS}/library)
    target_compile_definitions(pda_mbedtls_host PUBLIC MBEDTLS_CONFIG_FILE="${PDA_FIRMWARE_DIR}/port/rp2350/net/mbedtls_config.h"
                               PDA_TLS_HOST_TEST)
    target_compile_options(pda_mbedtls_host PRIVATE -w)
    # The Terminal's SSH (firmware/libssh2.cmake): libssh2 on the same mbedTLS.
    include(${PDA_FIRMWARE_DIR}/libssh2.cmake)
    add_library(pda_libssh2 STATIC ${PDA_LIBSSH2_SOURCES})
    target_include_directories(pda_libssh2 PUBLIC ${PDA_LIBSSH2_INCLUDE_DIRS})
    target_compile_definitions(pda_libssh2 PRIVATE ${PDA_LIBSSH2_DEFINITIONS})
    target_compile_options(pda_libssh2 PRIVATE -w)
    target_link_libraries(pda_libssh2 PUBLIC pda_mbedtls_host)
    target_compile_definitions(pda_shared PUBLIC PDA_HAVE_SSH=1)
    target_link_libraries(pda_shared PUBLIC pda_libssh2)
    # sim/ssh_sim.c (in the simulator and the unit tests' HAL) gives mbedTLS its randomness
    # and memory; pulled in before the mbedTLS library needs it.
    target_link_options(pda_shared INTERFACE -Wl,--undefined=mbedtls_hardware_poll)
endif()
if(OpenSSL_FOUND AND TARGET pda_mbedtls_host)
    add_executable(test_tls ${PDA_ROOT}/tests/unit/test_tls.c ${PDA_FIRMWARE_DIR}/port/rp2350/net_tls.c
                   ${PDA_ROOT}/assets/gen/ca_roots.c)
    target_compile_options(test_tls PRIVATE ${PDA_WARNINGS})
    target_include_directories(test_tls PRIVATE ${PDA_FIRMWARE_DIR}/port/rp2350 ${PDA_ROOT}/assets/gen
                               ${PDA_SHARED_INCLUDE_DIRS} ${PDA_ROOT}/tests/unit)
    target_link_libraries(test_tls PRIVATE pda_mbedtls_host OpenSSL::SSL OpenSSL::Crypto)
    add_test(NAME unit.test_tls COMMAND test_tls)
endif()
# The ST25R3916B driver is a vendored submodule, transport-injected (no Pico SDK), so it
# builds and tests on host.
target_sources(test_st25r3916 PRIVATE ${PDA_ROOT}/third_party/st25r3916b-driver/src/st25r3916.c)
target_include_directories(test_st25r3916 PRIVATE ${PDA_ROOT}/third_party/st25r3916b-driver/include)
# The Sharp memory LCD driver, likewise (drivers/lcd_sharp.c on the device).
target_sources(test_mip_lcd PRIVATE ${PDA_ROOT}/third_party/sharp-memory-lcd-driver/src/mip_lcd.c)
target_include_directories(test_mip_lcd PRIVATE ${PDA_ROOT}/third_party/sharp-memory-lcd-driver/include)
# The RV-3032-C7 RTC driver, likewise (drivers/clock_rv3032.c on the device).
target_sources(test_rv3032 PRIVATE ${PDA_ROOT}/third_party/rv3032-driver/src/rv3032.c)
target_include_directories(test_rv3032 PRIVATE ${PDA_ROOT}/third_party/rv3032-driver/include)
target_sources(test_tsc2007 PRIVATE ${PDA_ROOT}/third_party/tsc2007-driver/src/tsc2007.c)
target_include_directories(test_tsc2007 PRIVATE ${PDA_ROOT}/third_party/tsc2007-driver/include)
target_sources(test_tca8418 PRIVATE ${PDA_ROOT}/third_party/tca8418-driver/src/tca8418.c)
target_include_directories(test_tca8418 PRIVATE ${PDA_ROOT}/third_party/tca8418-driver/include)
target_sources(test_dbi_lcd PRIVATE ${PDA_ROOT}/third_party/mipi-dbi-lcd-driver/src/dbi_lcd.c)
target_include_directories(test_dbi_lcd PRIVATE ${PDA_ROOT}/third_party/mipi-dbi-lcd-driver/include)
target_sources(test_ft6x36 PRIVATE ${PDA_ROOT}/third_party/ft6x36-driver/src/ft6x36.c)
target_include_directories(test_ft6x36 PRIVATE ${PDA_ROOT}/third_party/ft6x36-driver/include)
target_sources(test_dac3100 PRIVATE ${PDA_ROOT}/third_party/tlv320dac3100-driver/src/tlv320dac3100.c)
target_include_directories(test_dac3100 PRIVATE ${PDA_ROOT}/third_party/tlv320dac3100-driver/include)
target_link_libraries(test_lua PRIVATE Threads::Threads)
# Native apps for the device: build Tally (C) with the Arm toolchain and check the
# app.bin it makes with the loader's own checks (tools/pdabuild.sh, test_native_bin).
find_program(PDA_ARM_GCC arm-none-eabi-gcc)
if(PDA_ARM_GCC AND Python3_FOUND)
    add_test(NAME native.tally_c_device
             COMMAND ${PDA_ROOT}/tools/pdabuild.sh --device --out ${CMAKE_CURRENT_BINARY_DIR}/native-device
                     --check $<TARGET_FILE:test_native_bin> ${PDA_ROOT}/sdk/examples/tally-c.pda)
endif()
find_program(PDA_RISCV_GCC NAMES riscv-none-elf-gcc riscv32-unknown-elf-gcc riscv64-unknown-elf-gcc
             HINTS $ENV{PDA_RISCV_GCC_DIR})
if(PDA_RISCV_GCC AND Python3_FOUND)
    add_test(NAME native.tally_c_riscv32
             COMMAND ${PDA_ROOT}/tools/pdabuild.sh --for riscv32 --out ${CMAKE_CURRENT_BINARY_DIR}/native-riscv32
                     --check $<TARGET_FILE:test_native_rv> ${PDA_ROOT}/sdk/examples/tally-c.pda)
    set_tests_properties(native.tally_c_riscv32 PROPERTIES ENVIRONMENT PDA_RISCV_GCC=${PDA_RISCV_GCC})
endif()
add_test(NAME unit.test_simlib COMMAND test_simlib ${CMAKE_CURRENT_BINARY_DIR}/unit-data/test_simlib)

# The firmware's own layers on the PC (docs/porting.md): every part that works on any chip and
# port/common/, as firmware/parts.cmake puts them together for a device, linked
#   test_port        with a port that simulates the board (tests/port/port_fake.c)
#   port_template    with the port to start from, which must keep up with hal/port.h
include(${PDA_FIRMWARE_DIR}/parts.cmake)
set(PDA_PARTS lcd_sharp clock_rv3032 touch_tsc2007 keys_tca8418 keys_gpio power_bq25185 light_pwm buzzer_pwm vibrate_pin
    torch_pwm wheel_adc nfc_st25r3916 modules_conn parts_serial card_sd)
set(PDA_PART_NEEDS_power_bq25185 keys_tca8418)
pda_device(test ${PDA_ROOT}/tests/port/device)
foreach(t test_port port_template)
    if(t STREQUAL test_port)
        set(PORT_FILES ${PDA_ROOT}/tests/port/test_port.c ${PDA_ROOT}/tests/port/port_fake.c
            ${PDA_ROOT}/tests/unit/sd_fake.c)
        set(PORT_DIR ${PDA_ROOT}/tests/port)
    else()
        set(PORT_FILES ${PDA_FIRMWARE_DIR}/port/template/main.c
            ${PDA_FIRMWARE_DIR}/port/template/port.c)
        set(PORT_DIR ${PDA_FIRMWARE_DIR}/port/template)
    endif()
    add_executable(${t} ${PORT_FILES} ${PDA_DEVICE_SOURCES} ${PDA_FIRMWARE_DIR}/os/words_builtin.c
                   ssh_sim.c)
    target_include_directories(${t} PRIVATE ${PORT_DIR} ${PDA_DEVICE_INCLUDE_DIRS}
                               ${PDA_ROOT}/tests ${PDA_ROOT}/tests/unit)
    target_compile_definitions(${t} PRIVATE ${PDA_DEVICE_DEFINITIONS} PDA_LCD_FITTED=1
                               PDA_PSRAM_MB=16)
    target_compile_options(${t} PRIVATE ${PDA_WARNINGS})
    target_link_libraries(${t} PRIVATE pda_shared Threads::Threads)
endforeach()
# The same with a color TFT module for a screen, as two devices (tests/port/device_color).
set(PDA_PARTS lcd_mipi_spi clock_rv3032 touch_ft6x36 keys_tca8418 card_sd)
set(PDA_DEVICE_LCD_MAX)
pda_device(test_color ${PDA_ROOT}/tests/port/device_color)
foreach(panel 1 2)
    add_executable(test_color${panel} ${PDA_ROOT}/tests/port/test_color.c
        ${PDA_ROOT}/tests/port/port_fake.c ${PDA_ROOT}/tests/unit/sd_fake.c ${PDA_DEVICE_SOURCES}
        ${PDA_FIRMWARE_DIR}/os/words_builtin.c ssh_sim.c)
    target_include_directories(test_color${panel} PRIVATE ${PDA_ROOT}/tests/port
        ${PDA_DEVICE_INCLUDE_DIRS} ${PDA_ROOT}/tests ${PDA_ROOT}/tests/unit)
    target_compile_definitions(test_color${panel} PRIVATE ${PDA_DEVICE_DEFINITIONS}
        PDA_LCD_FITTED=1 PDA_PSRAM_MB=8 TEST_PANEL=${panel})
    target_compile_options(test_color${panel} PRIVATE ${PDA_WARNINGS})
    target_link_libraries(test_color${panel} PRIVATE pda_shared Threads::Threads)
    add_test(NAME unit.test_color${panel} COMMAND test_color${panel})
endforeach()
# And with a TLV320DAC3100 for a speaker and headphones (tests/port/device_audio).
set(PDA_PARTS lcd_sharp clock_rv3032 touch_tsc2007 keys_tca8418 card_sd audio_tlv320dac3100)
pda_device(test_aout_dev ${PDA_ROOT}/tests/port/device_audio)
add_executable(test_aout ${PDA_ROOT}/tests/port/test_aout.c ${PDA_ROOT}/tests/port/port_fake.c
    ${PDA_ROOT}/tests/unit/sd_fake.c ${PDA_DEVICE_SOURCES} ${PDA_FIRMWARE_DIR}/os/words_builtin.c
    ssh_sim.c)
target_include_directories(test_aout PRIVATE ${PDA_ROOT}/tests/port ${PDA_DEVICE_INCLUDE_DIRS}
    ${PDA_ROOT}/tests ${PDA_ROOT}/tests/unit)
target_compile_definitions(test_aout PRIVATE ${PDA_DEVICE_DEFINITIONS} PDA_LCD_FITTED=1
    PDA_PSRAM_MB=8)
target_compile_options(test_aout PRIVATE ${PDA_WARNINGS})
target_link_libraries(test_aout PRIVATE pda_shared Threads::Threads)
add_test(NAME unit.test_aout COMMAND test_aout)
add_test(NAME unit.test_port COMMAND test_port)
add_test(NAME unit.test_port_boot COMMAND test_port boot)

# Generated font data must match assets/fonts/ (run tools/fontconv.py after editing).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME assets.fonts_up_to_date
             COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/fontconv.py --check)
    # The built-in apps' help pages, assets/help/ (tools/helpconv.py).
    add_test(NAME assets.help_up_to_date
             COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/helpconv.py --check)
    # The system's texts in other languages, assets/lang/strings.tsv (tools/trconv.py).
    add_test(NAME assets.languages_up_to_date
             COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/trconv.py --check)
    # Wake budgets (tools/wakebudget.py): how often each scripted day wakes the device
    file(GLOB power_scripts ${PDA_ROOT}/tests/power/*.txt)
    foreach(script ${power_scripts})
        get_filename_component(name ${script} NAME_WE)
        add_test(NAME power.${name}
                 COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/wakebudget.py --sim $<TARGET_FILE:pda-sim> ${script})
    endforeach()
    # The tests' kanji dictionary is made from its source (tools/mkkanji.py).
    add_test(NAME tools.mkkanji COMMAND sh -c "${Python3_EXECUTABLE} ${PDA_ROOT}/tools/mkkanji.py ${PDA_ROOT}/tests/unit/kanji-src mkkanji.tmp && cmp mkkanji.tmp ${PDA_ROOT}/tests/unit/ja.kanji")
    # Every device's folder, and what the parts say they need (tools/device.py).
    add_test(NAME tools.device COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tests/tools/test_device.py)
    # NOTICES.txt, beside every firmware download (tools/notices.py, docs/releasing.md).
    add_test(NAME tools.notices_up_to_date COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/notices.py --check)
    set_tests_properties(tools.notices_up_to_date PROPERTIES SKIP_RETURN_CODE 77)
    # The bring-up kit (docs/bringup.md): the console's bringup on the simulated board, read
    # back by tools/bringup.py, and a live run over a pseudo-terminal.
    add_test(NAME tools.bringup COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tests/tools/test_bringup.py
             $<TARGET_FILE:test_port>)
    # And the system icons, assets/icons/system.txt (tools/iconconv.py).
    add_test(NAME assets.icons_up_to_date
             COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/iconconv.py --check)
    # The native function table follows pda.h, in its append-only order (tools/pdaapi.py).
    add_test(NAME sdk.native_table COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/pdaapi.py --check)
    # The SDK docs' screenshots all come from listed test references (tools/docimages.py).
    add_test(NAME docs.images
             COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/docimages.py --check)
endif()

# SD card images written by the firmware's FAT code must pass dosfstools' checker.
find_program(FSCK_FAT fsck.fat)
find_program(MKFS_FAT mkfs.fat)
if(FSCK_FAT AND MKFS_FAT AND Python3_FOUND)
    add_test(NAME sd.image_check
             COMMAND ${PDA_ROOT}/tests/sd/image_check.sh $<TARGET_FILE:pda-sim>
                     ${CMAKE_CURRENT_BINARY_DIR}/sd-image-check)
endif()

# The SDK guide's example of an app maker's own test (sdk/docs/src/testing.md): kept beside
# the app with its own references, run on the device's default panel from another folder.
add_test(NAME sdk.example_test
         COMMAND pda-sim --headless --script ${PDA_ROOT}/sdk/examples/tests/tally.txt
                 --ref-dir ${PDA_ROOT}/sdk/examples/tests/ref
                 --out-dir ${CMAKE_CURRENT_BINARY_DIR}
                 --data-dir ${CMAKE_CURRENT_BINARY_DIR}/sim-data/sdk.example_test --clean-data
         WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# The compatibility check (docs/compatibility.md): every SDK example still installs, starts and
# stays open, on both PSRAM sizes, and the native function table only grew since the last
# release (sdk/native/pda_api.released).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    foreach(mb 8 16)
        add_test(NAME sdk.compat.${mb}
                 COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT}/tools/compat.py --sim $<TARGET_FILE:pda-sim>
                         --psram ${mb} --out ${CMAKE_CURRENT_BINARY_DIR}/sim-data/compat-${mb}
                 WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    endforeach()
endif()

# Headless screenshot tests: every tests/ui/*.txt script runs and must pass its checks.
file(GLOB PDA_UI_SCRIPTS CONFIGURE_DEPENDS ${PDA_ROOT}/tests/ui/*.txt)
# A script whose first line is "# themes: both" runs twice (mono, then --color) and names
# its references with $THEME.
foreach(script ${PDA_UI_SCRIPTS})
    get_filename_component(name ${script} NAME_WE)
    file(STRINGS ${script} first_line LIMIT_COUNT 1)
    # "# panel: NAME" in the first three lines runs it on that panel (--panel). The rest
    # run on the 2.7" panel they were made for, until the apps fit any screen
    # (docs/display.md).
    file(STRINGS ${script} head_lines LIMIT_COUNT 3)
    # "# needs: ssh" in the first three lines: only where the Terminal's SSH is built
    # (libssh2 on the SDK's mbedTLS, fetched by tools/bootstrap.sh).
    if(head_lines MATCHES "# needs: ssh" AND NOT TARGET pda_libssh2)
        message(STATUS "UI test ${name} skipped: no SSH in this build (tools/bootstrap.sh)")
        continue()
    endif()
    # "# lua-heap: KB" there: that Lua arena (--lua-heap), for pictures that show its size
    # and must not change with --psram.
    set(panel_args --panel jdi027)
    foreach(line ${head_lines})
        if(line MATCHES "^# panel: ([a-z0-9]+)")
            set(panel_args --panel ${CMAKE_MATCH_1})
        endif()
    endforeach()
    foreach(line ${head_lines})
        if(line MATCHES "^# device: ([a-z0-9]+)")
            set(panel_args --device ${CMAKE_MATCH_1}) # the phone (docs/phone.md)
        endif()
        if(line MATCHES "^# lua-heap: ([0-9]+)")
            list(APPEND panel_args --lua-heap ${CMAKE_MATCH_1})
        endif()
        if(line MATCHES "^# random: repeat")
            list(APPEND panel_args --repeat-random) # keys and codes the same each run
        endif()
    endforeach()
    if(first_line MATCHES "^# themes: both")
        set(variants mono color)
    else()
        set(variants single)
    endif()
    foreach(v ${variants})
        set(test_name ui.${name})
        set(extra)
        if(NOT v STREQUAL "single")
            set(test_name ui.${name}.${v})
            if(v STREQUAL "color")
                set(extra --color)
            endif()
        endif()
        add_test(NAME ${test_name}
                 COMMAND pda-sim --headless --script ${script} ${extra} ${panel_args}
                         --out-dir ${CMAKE_CURRENT_BINARY_DIR}
                         --data-dir ${CMAKE_CURRENT_BINARY_DIR}/sim-data/${test_name}
                         --clean-data)
    endforeach()
endforeach()

# The Web Bluetooth page's protocol code against the simulator (needs Node.js).
find_program(PDA_NODE node)
if(PDA_NODE)
    add_test(NAME web.pdalink
             COMMAND ${PDA_NODE} ${PDA_ROOT}/tests/web/link_test.mjs $<TARGET_FILE:pda-sim>
                     ${CMAKE_CURRENT_BINARY_DIR}/sim-data/web.pdalink)
    set_tests_properties(web.pdalink PROPERTIES TIMEOUT 120)
endif()

# The Terminal's SSH against a real OpenSSH server on this machine (tests/ssh/sshd_test.sh:
# its own sshd on 127.0.0.1, key logins only). Needs libssh2 (PDA_HAVE_SSH) and the
# simulator's real network (OpenSSL); skipped (77) where sshd is missing.
if(TARGET pda_libssh2 AND OpenSSL_FOUND)
    add_test(NAME ssh.sshd COMMAND ${PDA_ROOT}/tests/ssh/sshd_test.sh $<TARGET_FILE:pda-sim>)
    # File Transfer's SFTP against the same kind of server (tests/ssh/sftp_test.sh)
    add_test(NAME ssh.sftp COMMAND ${PDA_ROOT}/tests/ssh/sftp_test.sh $<TARGET_FILE:pda-sim>)
    set_tests_properties(ssh.sftp PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
    set_tests_properties(ssh.sshd PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 240)
endif()

if(PDA_FUZZ)
    add_executable(fuzz_readers EXCLUDE_FROM_ALL ${PDA_ROOT}/tests/fuzz/fuzz_readers.c)
    target_link_libraries(fuzz_readers PRIVATE pda_test_hal)
    target_link_options(fuzz_readers PRIVATE -fsanitize=address,undefined,fuzzer)
    # Japanese read aloud (tools/fuzz.sh SECONDS ja)
    add_executable(fuzz_ja EXCLUDE_FROM_ALL ${PDA_ROOT}/tests/fuzz/fuzz_ja.c)
    target_link_libraries(fuzz_ja PRIVATE pda_test_hal)
    target_link_options(fuzz_ja PRIVATE -fsanitize=address,undefined,fuzzer)
endif()

