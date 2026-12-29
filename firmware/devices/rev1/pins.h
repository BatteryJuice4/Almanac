/*
 * pins.h — Almanac Rev 1 (a bare RP2350B): how it is to be wired. A DRAFT until its schematic.
 *
 * This is the plan of 2026-11-25/26, with every signal on its own RP2350B pin. It was Rev 0's
 * too, until the Pico Plus 2 W turned out to have no inner pads (2026-12-21); Rev 0 moved to
 * the 26 edge pins (devices/rev0/pins.h), and the user kept this map for Rev 1 (2026-12-21,
 * docs/decisions.md). "Inner pad" below means the RP2350B's own pin of that number. Rev 1 has
 * its buttons on GPIO (drivers/keys_gpio.c) once its schematic is drawn; until then it keeps
 * Rev 0's TCA8418 lines below.
 *
 * Reserved pins (do not assign): GP23, GP24, GP25, GP29 are used by the RM2 / CYW43439
 * radio (WL_ON, data, CS, clock), as on the Pico 2 W. The Pico Plus 2 W also uses GP47
 * for the PSRAM chip select and GP45 for its user button.
 *
 * Rev 1 (RP2350B + RM2 module, decided 2026-11-21): the RM2 is wired to the same pins,
 * GPIO23 WL_ON, GPIO24 data (also host-wake IRQ), GPIO25 CS, GPIO29 clock, so the SDK's
 * cyw43 driver runs with its Pico 2 W defaults. They stay reserved on every revision.
 * On the RP2350B these are plain GPIOs: no conflict with the ADC pins (GPIO40-47) or
 * the PSRAM chip-select options (GPIO0/8/19/47).
 */
#ifndef PDA_DEVICE_PINS_H
#define PDA_DEVICE_PINS_H

#include "drivers/clock_rv3032.h"
#include "drivers/keys_tca8418.h"

#define PIN_RADIO_WL_ON 23
#define PIN_RADIO_DATA  24
#define PIN_RADIO_CS    25
#define PIN_RADIO_CLK   29

/* Main I2C bus: TSC2007 touch, TCA8418 keypad (Rev 0), RV-3032-C7 RTC. */
#define PIN_I2C_SDA  4 /* PROVISIONAL */
#define PIN_I2C_SCL  5 /* PROVISIONAL */
#define PIN_I2C_INST 0 /* i2c0 */
#define I2C_BAUD_HZ  100000

/* 7-bit I2C addresses (from the datasheets; verify strap pins on the breakouts). */
#define I2C_ADDR_TSC2007   0x48 /* TSC2007 datasheet: 1001 0 A1 A0, A1=A0=0 */
#define I2C_ADDR_TCA8418   0x34 /* TCA8418 datasheet: fixed address */
#define I2C_ADDR_RV3032    0x51 /* RV-3032-C7 application manual: fixed address */
#define I2C_ADDR_ID_EEPROM 0x50 /* 24AA02 on expansion modules, A2..A0 = 0 */

/* microSD socket on SPI0 (CLAUDE.md §3: power-gated, off unless in use). */
#define PIN_SD_MISO 16 /* PROVISIONAL: spi0 RX */
#define PIN_SD_CS   17 /* PROVISIONAL: driven as a GPIO, not the SPI block's CSn */
#define PIN_SD_SCK  18 /* PROVISIONAL: spi0 SCK */
#define PIN_SD_MOSI 19 /* PROVISIONAL: spi0 TX */
#define PIN_SD_DET  20 /* PROVISIONAL: socket card-detect switch to GND, low = card in */
#define PIN_SD_PWR  21 /* PROVISIONAL: load switch enable, high = card powered */
#define PIN_SD_INST 0  /* spi0 */

/* Infrared (port/rp2350/ir_pio.c; CLAUDE.md §3: the receiver is powered only while learning). */
#define PIN_IR_TX     14 /* PROVISIONAL: PIO 38 kHz carrier to the 940 nm LED's MOSFET gate */
#define PIN_IR_RX     15 /* PROVISIONAL: TSOP38238-style receiver output, low = carrier seen */
#define PIN_IR_RX_PWR 22 /* PROVISIONAL: powers the receiver through its RC filter (~0.45 mA) */

/* IrDA SIR transceiver, Vishay TFDU4101 (port/rp2350/irda_pio.c; beaming between Almanacs at
 * 115.2 kbit/s, separate from the remote-control IR above). User, 2026-11-26. SD has no
 * internal pull-up: the board pulls it up (100 kΩ to 3V3) so it stays off at boot. */
#define PIN_IRDA_TX 32 /* PROVISIONAL, inner pad: TXD, high = LED on (PIO SIR encoder) */
#define PIN_IRDA_RX 33 /* PROVISIONAL, inner pad: RXD, low pulse per 0 bit (PIO decoder) */
#define PIN_IRDA_SD 34 /* PROVISIONAL, inner pad: SD, high = shut down */

/* Expansion connector (drivers/modules_conn.c, docs/expansion.md). Rev 0 shares buses: I2C is
 * the main bus above (ID EEPROM at I2C_ADDR_ID_EEPROM), SPI is the microSD card's spi0
 * (PIN_SD_SCK/MOSI/MISO) with its own chip select. */
#define PIN_EXP_UART_TX   0 /* PROVISIONAL: uart0 TX, PDA -> module */
#define PIN_EXP_UART_RX   1 /* PROVISIONAL: uart0 RX */
#define PIN_EXP_INT       2 /* PROVISIONAL: module -> PDA, active low, open drain; wakes */
#define PIN_EXP_DET       3 /* PROVISIONAL: pulled up here, grounded by a module; wakes */
#define PIN_EXP_CS        6 /* PROVISIONAL: the module's SPI chip select, active low */
#define PIN_EXP_UART_INST 0 /* uart0 */
/* On the TCA8418 (Rev 0 has no free GPIO for them): */
#define TCA_EXP_PWR_EN 17 /* PROVISIONAL: TCA8418 GPIO (COL9): EXP_3V3 load switch, high = on */
#define TCA_EXP_GPIO   16 /* PROVISIONAL: TCA8418 GPIO (COL8): spare module signal */
#define EXP_POWER(on)  keys_tca8418_out(TCA_EXP_PWR_EN, (on))

/* NFC front end: ST25R3916B on its own SPI bus (drivers/nfc_st25r3916.c; chosen with the user
 * 2026-11-25). Its own bus keeps the SD card's mode-0 bus apart from the chip's mode 1, and
 * nothing drives a powered-off SD card. The chip sits behind a load switch (CLAUDE.md §3:
 * fully off unless in use or "Wake on NFC tap" is on); the switch's enable needs a
 * pull-down on the board so the chip stays off through reset. */
#define PIN_NFC_SCK  10 /* PROVISIONAL: spi1 SCK */
#define PIN_NFC_MOSI 11 /* PROVISIONAL: spi1 TX */
#define PIN_NFC_MISO 12 /* PROVISIONAL: spi1 RX (pulled down: reads 0 with no chip) */
#define PIN_NFC_CS   13 /* PROVISIONAL: BSS, driven as a GPIO, active low */
#define PIN_NFC_IRQ  7  /* PROVISIONAL: chip IRQ, active high, push-pull; also drives a 2N7002
                         * pulling PIN_KEYPAD_INT low, which wakes (docs/power.md) */
#define PIN_NFC_PWR  8  /* PROVISIONAL: load switch enable, high = chip powered */
#define PIN_NFC_INST 1  /* spi1 */

/*
 * Phase 1 devices (chosen with the user 2026-11-25, docs/decisions.md). The Pico Plus 2 W
 * brings the RP2350B's extra GPIOs out on two rows of pads inside the headers; which
 * numbers sit there is from Pimoroni's board file (pins.csv lists GP0-22 and GP25-47) and
 * is TO CONFIRM against the board's printed pinout. GP43 (VSYS monitor), GP45 (BOOT) and
 * GP47 (PSRAM CS) are used on the module. On the RP2350B the ADC inputs are GP40-47
 * (GP26-29 are ADC only on the RP2350A).
 */

/* Display: Sharp LS044Q7DH01 memory LCD on its own PIO-driven serial bus (header pins).
 * EXTCOMIN comes from the RTC's 1 Hz CLKOUT (no GPIO); EXTMODE is strapped high. */
#define LCD_NAME      "ls044"
#define LCD_PANEL_W   320 /* as the spec counts them; turned to portrait by LCD_ROT */
#define LCD_PANEL_H   240
#define LCD_PITCH_UM  284
#define LCD_ROT       MIP_ROT_90 /* how it sits: MIP_ROT_270 if the picture is upside down */
#define LCD_WHITE_ONE true       /* Sharp's sheet does not state the polarity: to check */
#define LCD_SCLK_HZ   2000000    /* the most LCP2111038A Table 6-3-1 allows (1 MHz typical) */
#define LCD_EXTCOMIN(on) clock_rv3032_clkout(on)
#define PIN_LCD_DISP     9  /* PROVISIONAL: DISP, high = image shown */
#define PIN_LCD_SCLK     26 /* PROVISIONAL: SCLK (PIO) */
#define PIN_LCD_SI       27 /* PROVISIONAL: SI (PIO) */
#define PIN_LCD_SCS      28 /* PROVISIONAL: SCS, active HIGH (PIO side-set or GPIO) */
#define PIN_LCD_BOOST_EN 30 /* PROVISIONAL, inner pad: the panel's 5 V boost, high = on */

/* The front light: 4 white LEDs at the screen's corners in one series string on a TI
 * TPS61160 (CLAUDE.md §8, 2026-11-26): this pin is its CTRL input, high = on, PWM dimming at
 * 5-100 kHz (SLVS791), under 1 µA while held low. Its CTRL start-up timing (PWM mode, not
 * its one-wire mode) is to check at the schematic. */
#define PIN_FRONTLIGHT_PWM 31 /* PROVISIONAL, inner pad: front-light LED driver PWM */
#define LIGHT_PWM_HZ 25000 /* above hearing, in case the driver's inductor sings */
/* No buzzer on Rev 1 (2026-12-28): alerts through the speakers; GP37 is free. */
#define PIN_TOUCH_PENIRQ   38 /* PROVISIONAL, inner pad: TSC2007 PENIRQ, active low; wakes */
#define PIN_KEYPAD_INT     39 /* PROVISIONAL, inner pad: TCA8418 INT, active low; wakes */
#define PIN_RTC_INT        44 /* PROVISIONAL, inner pad: RV-3032-C7 INT, active low; wakes */
#define PIN_BATT_ADC       40 /* PROVISIONAL, inner pad: battery divider (ADC0) */
#define PIN_WHEEL_ADC      41 /* PROVISIONAL, inner pad: brightness wheel wiper (ADC1) */
#define PIN_SENSE_EN       42 /* PROVISIONAL, inner pad: powers the divider + wheel, high = on */
#define PIN_VIBRATE        46 /* PROVISIONAL, inner pad: vibration motor MOSFET, high = on */
/* Rev 0 buttons: a 4 x 4 matrix on the TCA8418 (user, 2026-11-26): ROW0-3 x COL0-3, a
 * diode footprint at every position so any combination works, positions fitted as
 * needed. ROW4-6 and COL4 stay spare (a 5th column makes it 4 x 5 with no new chip).
 * KEYPAD_MAP lists the fitted buttons as X(row, col, key code); positions not listed are
 * ignored, so a board with fewer buttons just has a shorter list. Rev 1 has its buttons
 * on RP2350B GPIO instead (§2). */
#define KEYPAD_ROWS 0x0Fu  /* ROW0-3 */
#define KEYPAD_COLS 0x00Fu /* COL0-3 */
#define KEYPAD_MAP(X)       \
    X(0, 0, KEY_POWER)      \
    X(0, 1, KEY_APP1)       \
    X(0, 2, KEY_APP2)       \
    X(1, 0, KEY_APP3)       \
    X(1, 1, KEY_APP4)       \
    X(1, 2, KEY_UP)         \
    X(2, 0, KEY_DOWN)       \
    X(2, 1, KEY_LEFT)       \
    X(2, 2, KEY_RIGHT)      /* PROVISIONAL: positions to match the schematic */

/* On the TCA8418 (spare inputs): charger and wireless-charging status, and USB power
 * (BQ25185 STAT1/2 cannot tell "on battery" from "full on USB", SLUSF65B Table 6-2). */
#define TCA_CHG_STAT1 15 /* PROVISIONAL: BQ25185 STAT1 (open drain) */
#define TCA_CHG_STAT2 14 /* PROVISIONAL: BQ25185 STAT2 (open drain) */
#define TCA_QI_STAT   13 /* PROVISIONAL: Qi receiver "power present" */
#define TCA_VBUS_DET  7  /* PROVISIONAL: ROW7, USB VBUS through a divider (user, 2026-11-26) */


/*
 * What the TCA8418's spare pins do (drivers/keys_tca8418.h). EXP_3V3 is off at the start, and
 * the module's spare line floats with the module unpowered (no pull-up feeding it, §3 rule
 * 5). BQ25185 STAT1/2 are open drain: pull-ups on (they sit low only on outside power; the
 * ~105 kΩ internal pull-up is inside the 1 µA leakage budget, SLUSF65B 5.5). The Qi
 * receiver's status and the VBUS divider are driven: no pull-up. PROVISIONAL until the
 * parts' pins are in the schematic.
 */
#define TCA_SPARE_PINS                                                                            \
    {TCA_EXP_PWR_EN, TCA_OUT_LOW}, {TCA_EXP_GPIO, TCA_IN}, {TCA_CHG_STAT1, TCA_STATUS_PULLUP},    \
        {TCA_CHG_STAT2, TCA_STATUS_PULLUP}, {TCA_QI_STAT, TCA_STATUS},                            \
        {TCA_VBUS_DET, TCA_STATUS}

#endif /* PDA_DEVICE_PINS_H */
