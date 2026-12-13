# Almanac Rev 0: a Pimoroni Pico Plus 2 W (RP2350B, 16 MB flash, 8 MB PSRAM, RM2 radio) on
# the carrier board, and the bare module on its own: every part may be missing.
set(PDA_CHIP rp2350)
set(PDA_CHIP_BOARD pimoroni_pico_plus2_w_rp2350) # the Pico SDK's board file
set(PDA_DEVICE_PSRAM_MB 8)

# In the order they are started. What each needs in pins.h: the top of its file.
set(PDA_PARTS
    lcd_sharp        # Sharp LS044Q7DH01 (-DPDA_LCD_FITTED=ON when one is connected)
    clock_rv3032     # also the display's COM inversion clock
    touch_tsc2007
    keys_tca8418     # 4 x 4 buttons; EXP_3V3's switch; the charger's status lines
    power_bq25185
    light_pwm
    buzzer_pwm
    vibrate_pin
    wheel_adc
    irda_pio         # Vishay TFDU4101
    nfc_st25r3916
    modules_conn
    card_sd
    ir_pio           # remote control: an LED and a receiver
    radio_cyw43      # Wi-Fi, TLS and Bluetooth LE on the module's RM2
    usb_tinyusb
    native_arm
)
# On the carrier, and impossible to ask for: started only if the carrier's TCA8418 is there
# (on the bare module their pins float).
set(PDA_PART_NEEDS_power_bq25185 keys_tca8418)
set(PDA_PART_NEEDS_light_pwm keys_tca8418)
set(PDA_PART_NEEDS_buzzer_pwm keys_tca8418)
set(PDA_PART_NEEDS_vibrate_pin keys_tca8418)
set(PDA_PART_NEEDS_wheel_adc keys_tca8418)
set(PDA_PART_NEEDS_irda_pio keys_tca8418)
