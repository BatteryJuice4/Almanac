# Almanac Rev 1: a bare RP2350B with an RM2 radio, 16 MB flash and 16 MB PSRAM. A DRAFT: the
# schematic is not drawn, so it has Rev 0's pins (pins.h here) and Rev 0's button chip; its
# buttons will be on the chip's own pins (drivers/keys_gpio.c). The final chip itself is
# open (CLAUDE.md §8).
include(${CMAKE_CURRENT_LIST_DIR}/../rev0/device.cmake)
set(PDA_DEVICE_PSRAM_MB 16)
