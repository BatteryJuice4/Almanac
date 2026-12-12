# parts.cmake — the parts only this chip's port has: its radio, USB, infrared. For each,
#   pda_part(NAME radio_xyz GIVES wifi bt SOURCES ${CMAKE_CURRENT_LIST_DIR}/radio_xyz.c)
# where `GIVES` names the groups of hal.h functions its files write (firmware/parts.cmake,
# PDA_HAL_GROUPS). Not needed for a first start.
