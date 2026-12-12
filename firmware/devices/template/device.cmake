# A device to start from (docs/porting.md "A new device"). Copy this folder, give it the
# device's name, and build it with
#   cmake -S firmware -B build-mine -G Ninja -DPDA_DEVICE=mine && cmake --build build-mine
#
# As it stands: a Pimoroni Pico Plus 2 W, a microSD socket and three buttons to ground. No
# display: the OS runs, and you talk to it over the USB serial console (`help`, `check`).

# The chip: a folder in firmware/port/.
set(PDA_CHIP rp2350)
# For the rp2350 port: the Pico SDK's board file (flash, PSRAM and radio pins), and how much
# PSRAM the big buffers are laid out for: 8 or 16 (MB).
set(PDA_CHIP_BOARD pimoroni_pico_plus2_w_rp2350)
set(PDA_DEVICE_PSRAM_MB 8)

# The parts it has, in the order they are started (firmware/parts.cmake and
# firmware/port/rp2350/parts.cmake list them all). What is not listed is simply not there,
# and the OS copes. The top of each part's file says what it needs in pins.h.
set(PDA_PARTS
    card_sd
    keys_gpio
    usb_tinyusb
    native_arm
#   radio_cyw43      # this board's Wi-Fi and Bluetooth
#   lcd_sharp        # -DPDA_LCD_FITTED=ON once it is connected
#   touch_tsc2007
#   clock_rv3032
#   parts_serial     # a GPS, a modem...: see device.c
)

# A part that can't be asked whether it is there, on a board that may be missing:
# set(PDA_PART_NEEDS_light_pwm keys_tca8418)
