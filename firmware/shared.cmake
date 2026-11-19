# Code shared by the firmware and the simulator (os/, ui/, apps/, later lua/).
# It must only include hal.h, never Pico SDK or SDL headers.
#
# Include this file, then link the PDA_SHARED_SOURCES into a target and add
# PDA_SHARED_INCLUDE_DIRS to its include path.

set(PDA_FIRMWARE_DIR ${CMAKE_CURRENT_LIST_DIR})

set(PDA_SHARED_SOURCES
    ${PDA_FIRMWARE_DIR}/os/evt.c
    ${PDA_FIRMWARE_DIR}/os/os.c
    ${PDA_FIRMWARE_DIR}/ui/fb.c
    ${PDA_FIRMWARE_DIR}/apps/testpattern/testpattern.c
)

set(PDA_SHARED_INCLUDE_DIRS
    ${PDA_FIRMWARE_DIR}
    ${PDA_FIRMWARE_DIR}/hal
)
