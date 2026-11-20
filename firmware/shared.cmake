# Code shared by the firmware and the simulator (os/, ui/, apps/, later lua/).
# It must only include hal.h, never Pico SDK or SDL headers.
#
# Include this file, then link the PDA_SHARED_SOURCES into a target and add
# PDA_SHARED_INCLUDE_DIRS to its include path.

set(PDA_FIRMWARE_DIR ${CMAKE_CURRENT_LIST_DIR})
get_filename_component(PDA_ROOT_DIR ${PDA_FIRMWARE_DIR}/.. ABSOLUTE)

set(PDA_SHARED_SOURCES
    ${PDA_FIRMWARE_DIR}/os/evt.c
    ${PDA_FIRMWARE_DIR}/os/os.c
    ${PDA_FIRMWARE_DIR}/os/fs.c
    ${PDA_FIRMWARE_DIR}/os/json.c
    ${PDA_FIRMWARE_DIR}/os/cfg.c
    ${PDA_FIRMWARE_DIR}/os/dt.c
    ${PDA_FIRMWARE_DIR}/os/alarm.c
    ${PDA_FIRMWARE_DIR}/os/tz.c
    ${PDA_FIRMWARE_DIR}/os/vtext.c
    ${PDA_FIRMWARE_DIR}/os/strpool.c
    ${PDA_FIRMWARE_DIR}/drivers/sd_spi.c
    ${PDA_FIRMWARE_DIR}/drivers/fat_vol.c
    ${PDA_ROOT_DIR}/third_party/fatfs/ff.c
    ${PDA_ROOT_DIR}/third_party/fatfs/ffunicode.c
    ${PDA_FIRMWARE_DIR}/ui/fb.c
    ${PDA_FIRMWARE_DIR}/ui/font.c
    ${PDA_FIRMWARE_DIR}/ui/draw.c
    ${PDA_FIRMWARE_DIR}/ui/theme.c
    ${PDA_FIRMWARE_DIR}/ui/form.c
    ${PDA_FIRMWARE_DIR}/ui/modal.c
    ${PDA_FIRMWARE_DIR}/ui/silk.c
    ${PDA_FIRMWARE_DIR}/ui/kbd.c
    ${PDA_FIRMWARE_DIR}/ui/pick.c
    ${PDA_FIRMWARE_DIR}/ui/stroke.c
    ${PDA_FIRMWARE_DIR}/ui/stroke_help.c
    ${PDA_FIRMWARE_DIR}/apps/apps.c
    ${PDA_FIRMWARE_DIR}/apps/icons.c
    ${PDA_FIRMWARE_DIR}/apps/calc/calc.c
    ${PDA_FIRMWARE_DIR}/apps/calc/calc_engine.c
    ${PDA_FIRMWARE_DIR}/apps/clock/clock.c
    ${PDA_FIRMWARE_DIR}/apps/gallery/gallery.c
    ${PDA_FIRMWARE_DIR}/apps/launcher/launcher.c
    ${PDA_FIRMWARE_DIR}/apps/memo/memo.c
    ${PDA_FIRMWARE_DIR}/apps/memo/memo_db.c
    ${PDA_FIRMWARE_DIR}/apps/todo/todo.c
    ${PDA_FIRMWARE_DIR}/apps/todo/todo_db.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/datebook.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/dbk_db.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/dbk_rule.c
    ${PDA_FIRMWARE_DIR}/apps/address/address.c
    ${PDA_FIRMWARE_DIR}/apps/address/addr_db.c
    ${PDA_FIRMWARE_DIR}/apps/settings/settings.c
    ${PDA_FIRMWARE_DIR}/apps/stub/stub.c
    ${PDA_FIRMWARE_DIR}/apps/testpattern/testpattern.c
    ${PDA_ROOT_DIR}/assets/gen/fonts.c
)

set(PDA_SHARED_INCLUDE_DIRS
    ${PDA_FIRMWARE_DIR}
    ${PDA_FIRMWARE_DIR}/hal
    ${PDA_FIRMWARE_DIR}/drivers        # ffconf.h
    ${PDA_ROOT_DIR}/third_party/fatfs
)

# Third-party FatFs: built as shipped, without our warning flags.
set_source_files_properties(
    ${PDA_ROOT_DIR}/third_party/fatfs/ff.c ${PDA_ROOT_DIR}/third_party/fatfs/ffunicode.c
    PROPERTIES COMPILE_OPTIONS "-w")
