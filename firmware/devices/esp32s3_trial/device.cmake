# esp32s3_trial: made by tools/device.py (docs/porting.md "A new device").
set(PDA_CHIP esp32s3)
set(PDA_CHIP_BOARD esp32s3_r8)
set(PDA_DEVICE_PSRAM_MB 8)
set(PDA_DEVICE_LCD_FITTED ON) # the display can't be asked whether it is there

# The parts it has, in the order they are started.
set(PDA_PARTS
    lcd_sharp        # Sharp memory LCD (LS044Q7DH01 and its relatives)
    clock_rv3032     # Micro Crystal RV-3032-C7 clock and alarm
    touch_tsc2007    # resistive touch on a TI TSC2007
    keys_gpio        # buttons on the chip's own pins
    light_pwm        # a screen light dimmed by one pin
    wheel_adc        # brightness wheel
    modules_conn     # the expansion connector
    card_sd          # microSD card on SPI
)
