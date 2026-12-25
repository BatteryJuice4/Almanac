# simlib.cmake — the simulator as a library (simlib.h), for programs that embed it
# (Almanac Studio) and for sim/CMakeLists.txt. Include firmware/shared.cmake first.
# Needs libpng, threads and ${CMAKE_DL_LIBS} (native apps are dlopen()ed); no SDL.
#
#   PDA_SIMLIB_SOURCES       the simulated device: HAL, scripts, fakes, boot, simlib.c
#   PDA_SIMLIB_INCLUDE_DIRS  (with PDA_SHARED_INCLUDE_DIRS)
#   PDA_SIMLIB_DEFINITIONS   (with PDA_SHARED_DEFINITIONS): the largest panel, FAT mkfs
#
# Optional, private to the program: PDA_SIM_ROOT_DIR="<this repository>" (where the
# copydir script command finds relative folders; default: the working directory; $PDA_SIM_ROOT wins) and
# PDA_SIM_REF_DIR (the check command's reference images).
set(PDA_SIMLIB_DIR ${CMAKE_CURRENT_LIST_DIR})
set(PDA_SIMCORE_SOURCES
    ${PDA_SIMLIB_DIR}/hal_sim.c
    ${PDA_SIMLIB_DIR}/fw_sim.c
    ${PDA_SIMLIB_DIR}/is_const.c
    ${PDA_SIMLIB_DIR}/speed.c
    ${PDA_SIMLIB_DIR}/phone_sim.c
    ${PDA_SIMLIB_DIR}/boot.c
    ${PDA_SIMLIB_DIR}/../firmware/os/words_builtin.c  # the built-in English word list
    ${PDA_SIMLIB_DIR}/script.c
    ${PDA_SIMLIB_DIR}/png_io.c
    ${PDA_SIMLIB_DIR}/fs_posix.c
    ${PDA_SIMLIB_DIR}/mesh_fake.c
    ${PDA_SIMLIB_DIR}/env_fake.c
    ${PDA_SIMLIB_DIR}/radio_fake.c
    ${PDA_SIMLIB_DIR}/serial_fake.c
    ${PDA_SIMLIB_DIR}/maker_fake.c
    ${PDA_SIMLIB_DIR}/camera_fake.c
    ${PDA_SIMLIB_DIR}/../modules/camera/src/cammod.c
    ${PDA_SIMLIB_DIR}/../modules/camera/src/ean.c
    ${PDA_SIMLIB_DIR}/gps_fake.c
    ${PDA_SIMLIB_DIR}/kbd_fake.c
    ${PDA_SIMLIB_DIR}/../modules/keyboard/src/sled.c
    ${PDA_SIMLIB_DIR}/../modules/keyboard/src/keymap.c
    ${PDA_SIMLIB_DIR}/audio_fake.c
    ${PDA_SIMLIB_DIR}/ble_fake.c
    ${PDA_SIMLIB_DIR}/aout_fake.c
    ${PDA_SIMLIB_DIR}/../modules/audio/src/audmod.c
    ${PDA_SIMLIB_DIR}/thermal_fake.c
    ${PDA_SIMLIB_DIR}/parts_sim.c
    ${PDA_SIMLIB_DIR}/fprint_fake.c
    ${PDA_SIMLIB_DIR}/cell_fake.c
    ${PDA_SIMLIB_DIR}/../modules/thermal/src/thermod.c
    ${PDA_SIMLIB_DIR}/nfc_fake.c
    ${PDA_SIMLIB_DIR}/irda_fake.c
    ${PDA_SIMLIB_DIR}/mail_fake.c
    ${PDA_SIMLIB_DIR}/net_sim.c
    ${PDA_SIMLIB_DIR}/telnet_fake.c
    ${PDA_SIMLIB_DIR}/irc_fake.c
    ${PDA_SIMLIB_DIR}/weather_fake.c
    ${PDA_SIMLIB_DIR}/web_fake.c
    ${PDA_SIMLIB_DIR}/dav_fake.c
    ${PDA_SIMLIB_DIR}/linkpc_fake.c
    ${PDA_SIMLIB_DIR}/ssh_sim.c
)
set(PDA_SIMLIB_SOURCES ${PDA_SIMCORE_SOURCES} ${PDA_SIMLIB_DIR}/simlib.c ${PDA_SIMLIB_DIR}/debug.c
    ${PDA_SIMLIB_DIR}/ed25519_sign.c)
set(PDA_SIMLIB_INCLUDE_DIRS ${PDA_SIMLIB_DIR} ${PDA_SIMLIB_DIR}/../modules/keyboard/src
    ${PDA_SIMLIB_DIR}/../modules/audio/src ${PDA_SIMLIB_DIR}/../modules/thermal/src
    ${PDA_SIMLIB_DIR}/../modules/camera/src)
# The simulator's biggest panel (ls032, 336 x 536); the firmware keeps 240 x 400.
set(PDA_SIMLIB_DEFINITIONS PDA_FAT_MKFS HAL_LCD_MAX_WIDTH=480 HAL_LCD_MAX_HEIGHT=800)

# The built-in word list (docs/words.md), pulled into os/words_builtin.c by .incbin.
# And the Japanese font (ui/font_ja.h).
get_filename_component(PDA_FONT_JA ${PDA_SIMLIB_DIR}/../assets/fonts/ja/ja.font ABSOLUTE)
get_filename_component(PDA_WORDS_EN ${PDA_SIMLIB_DIR}/../assets/words/en.words ABSOLUTE)
set_source_files_properties(${PDA_SIMLIB_DIR}/../firmware/os/words_builtin.c PROPERTIES
    COMPILE_DEFINITIONS "PDA_WORDS_EN=\"${PDA_WORDS_EN}\";PDA_FONT_JA=\"${PDA_FONT_JA}\""
    OBJECT_DEPENDS "${PDA_WORDS_EN};${PDA_FONT_JA}")
