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
    ${PDA_FIRMWARE_DIR}/ui/fb.c
    ${PDA_FIRMWARE_DIR}/ui/font.c
    ${PDA_FIRMWARE_DIR}/ui/draw.c
    ${PDA_FIRMWARE_DIR}/ui/theme.c
    ${PDA_FIRMWARE_DIR}/ui/form.c
    ${PDA_FIRMWARE_DIR}/ui/modal.c
    ${PDA_FIRMWARE_DIR}/apps/apps.c
    ${PDA_FIRMWARE_DIR}/apps/gallery/gallery.c
    ${PDA_FIRMWARE_DIR}/apps/testpattern/testpattern.c
    ${PDA_ROOT_DIR}/assets/gen/fonts.c
)

set(PDA_SHARED_INCLUDE_DIRS
    ${PDA_FIRMWARE_DIR}
    ${PDA_FIRMWARE_DIR}/hal
)
