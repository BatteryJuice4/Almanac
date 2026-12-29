# Almanac Rev 1: a bare RP2350B with an RM2 radio, 16 MB flash and 16 MB PSRAM. A DRAFT: the
# schematic is not drawn, so it has the earlier plan's pins (pins.h here, kept by the user
# 2026-12-21 when Rev 0 moved to the module's edge pins) and Rev 0's button chip; its
# buttons will be on the chip's own pins (drivers/keys_gpio.c). The final chip itself is
# open (CLAUDE.md §8).
include(${CMAKE_CURRENT_LIST_DIR}/../rev0/device.cmake)
set(PDA_DEVICE_PSRAM_MB 16)
# No buzzer on Rev 1's board (user, 2026-12-28): alerts sound through the speaker
# (docs/audio-out.md "Alerts on the speaker", port/common/tones.c); the coin motor still
# shakes. The codec part (audio_tlv320dac3100) joins this list with its pins, which come with
# the processor block once the chip is chosen; until then this draft has no alert sound.
list(REMOVE_ITEM PDA_PARTS buzzer_pwm)
