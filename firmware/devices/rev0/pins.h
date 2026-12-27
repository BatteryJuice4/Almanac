/*
 * pins.h — Almanac Rev 0: how it is wired. The only place where its pin numbers are written
 * (CLAUDE.md §2); drivers/ and the port read them from here.
 *
 * STATUS: BEING DRAWN. The Pico Plus 2 W brings out only GP0-22 and GP26-28 (no inner pads;
 * Pimoroni's schematic, 2026-12-21), so Rev 0 follows the 26-pin plan of hardware/rev0/README.md
 * (approved by the user 2026-12-21, for Rev 0 only: Rev 1 keeps the earlier map, devices/rev1/).
 * Each schematic block changes its own lines here, in the same commit (CLAUDE.md §10 rule 6):
 * lines marked DRAWN match hardware/rev0/sheets/; PROVISIONAL ones are the earlier plan, still to
 * move with their blocks (an "inner pad" number there does not exist on this module).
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
#include "port_xpin.h"

#define PIN_RADIO_WL_ON 23
#define PIN_RADIO_DATA  24
#define PIN_RADIO_CS    25
#define PIN_RADIO_CLK   29

/* Main I2C bus: TSC2007 touch, TCA8418 keypad (Rev 0), RV-3032-C7 RTC. */
#define PIN_I2C_SDA  4 /* DRAWN (block 1) */
#define PIN_I2C_SCL  5 /* DRAWN (block 1) */
#define PIN_I2C_INST 0 /* i2c0 */
#define I2C_BAUD_HZ  100000

/* 7-bit I2C addresses (from the datasheets; verify strap pins on the breakouts). */
#define I2C_ADDR_TSC2007   0x48 /* TSC2007 datasheet: 1001 0 A1 A0, A1=A0=0 */
#define I2C_ADDR_TCA8418   0x34 /* TCA8418 datasheet: fixed address */
#define I2C_ADDR_RV3032    0x51 /* RV-3032-C7 application manual: fixed address */
#define I2C_ADDR_ID_EEPROM 0x50 /* 24AA02 on expansion modules, A2..A0 = 0 */

/* The power switches: a TI TCA6408A I2C output expander (hardware/rev0 block 2, DRAWN), its pins
 * 0-7 reached as PORT_XPIN(0-7) through port_pin (hal/port.h; port/common/xpin.c). It starts with
 * every pin an input; the board's 1 MΩ pull-downs (100 kΩ pull-up on the IrDA's SD) keep each
 * rail off until the pin is set. */
#define XPIN_I2C_ADDR 0x20 /* SCPS192E: ADDR low */

/* microSD socket on SPI0 (CLAUDE.md §3: power-gated, off unless in use). */
#define PIN_SD_MISO 16 /* DRAWN: spi0 RX (SPI0_MISO, shared with the module connector) */
#define PIN_SD_CS   17 /* DRAWN: driven as a GPIO, not the SPI block's CSn */
#define PIN_SD_SCK  18 /* DRAWN: spi0 SCK (SPI0_SCK) */
#define PIN_SD_MOSI 19 /* DRAWN: spi0 TX (SPI0_MOSI) */
#define PIN_SD_PWR  PORT_XPIN(2) /* DRAWN: the expander's P2, load switch enable, high = on */
#define PIN_SD_INST 0  /* spi0 */

/* Infrared (port/rp2350/ir_pio.c; CLAUDE.md §3: the receiver is powered only while learning). */
#define PIN_IR_TX     14 /* DRAWN: PIO 38 kHz carrier to the 940 nm LED's MOSFET gate; also IrDA TXD */
#define PIN_IR_RX     15 /* DRAWN: TSOP38238 receiver output, low = carrier seen (no pulls while off) */
#define PIN_IR_RX_PWR PORT_XPIN(4) /* DRAWN: the expander's P4 powers the receiver (~0.45 mA) */
#define PIN_IR_LED_EN PORT_XPIN(5) /* DRAWN: the expander's P5, the 940 nm LED's supply (block 9) */

/* IrDA SIR transceiver, Vishay TFDU4101 (port/rp2350/irda_pio.c; beaming between Almanacs at
 * 115.2 kbit/s, separate from the remote-control IR above). User, 2026-11-26. SD has no
 * internal pull-up: the board pulls it up (100 kΩ to 3V3) so it stays off at boot. */
#define PIN_IRDA_TX 14 /* DRAWN: TXD, high = LED on (PIO SIR encoder); shared with PIN_IR_TX: the
                        * TFDU4101 ignores TXD while shut down, the remote LED's supply is off while
                        * IrDA is on (ir_pio.c, irda_pio.c) */
#define PIN_IRDA_RX 21 /* DRAWN: RXD, low pulse per 0 bit (PIO decoder) */
#define PIN_IRDA_SD PORT_XPIN(6) /* DRAWN: the expander's P6, SD, high = shut down */

/* Expansion connector (drivers/modules_conn.c, docs/expansion.md). Rev 0 shares buses: I2C is
 * the main bus above (ID EEPROM at I2C_ADDR_ID_EEPROM), SPI is the microSD card's spi0
 * (PIN_SD_SCK/MOSI/MISO) with its own chip select. */
#define PIN_EXP_UART_TX   0 /* DRAWN (block 11): uart0 TX, PDA -> module */
#define PIN_EXP_UART_RX   1 /* DRAWN (block 11): uart0 RX */
#define PIN_EXP_CS        6 /* DRAWN (block 11): the module's SPI chip select, active low */
#define PIN_EXP_UART_INST 0 /* uart0 */
/* On the TCA8418 (Rev 0 has no free GPIO for them). The module's INT moved here at block 5 so
 * the touch PENIRQ has GP2 to itself; the connector's spare EXP_GPIO is not wired on Rev 0. */
#define TCA_EXP_PWR_EN 17 /* DRAWN (block 11): TCA8418 GPIO (COL9): EXP_3V3 load switch, high = on */
#define TCA_EXP_INT    16 /* DRAWN (block 11): COL8, module -> PDA, active low, open drain; wakes through
                           * the keypad's INT (block 11 draws it) */
#define TCA_EXP_DET    14 /* DRAWN (block 6): COL6, grounded by a module (pulled up in the TCA8418);
                           * was ROW5 until 2026-12-27 (swapped with CHG_STAT2 for routing) */
#define TCA_SD_DET     6  /* DRAWN (block 7): ROW6, the microSD socket's switch to GND, low = card in;
                           * pulled up by 1 MΩ on the board, not the TCA8418's ~105 kΩ (3 µA, not 31,
                           * while a card is in) */
#define EXP_POWER(on)  keys_tca8418_out(TCA_EXP_PWR_EN, (on))

/* NFC front end: ST25R3916B on its own SPI bus (drivers/nfc_st25r3916.c; chosen with the user
 * 2026-11-25). Its own bus keeps the SD card's mode-0 bus apart from the chip's mode 1, and
 * nothing drives a powered-off SD card. The chip sits behind a load switch (CLAUDE.md §3:
 * fully off unless in use or "Wake on NFC tap" is on); the switch's enable needs a
 * pull-down on the board so the chip stays off through reset. */
#define PIN_NFC_SCK  10 /* DRAWN: spi1 SCK */
#define PIN_NFC_MOSI 11 /* DRAWN: spi1 TX */
#define PIN_NFC_MISO 12 /* DRAWN: spi1 RX (pulled down: reads 0 with no chip) */
#define PIN_NFC_CS   13 /* DRAWN: BSS, driven as a GPIO, active low */
#define PIN_NFC_IRQ  7  /* DRAWN: chip IRQ, active high, push-pull; also drives a 2N7002
                         * pulling PIN_KEYPAD_INT low, which wakes (docs/power.md; Q3 in block 8) */
#define PIN_NFC_PWR  PORT_XPIN(3) /* DRAWN: the expander's P3, load switch enable, high = on */
#define PIN_NFC_INST 1  /* spi1 */

/*
 * Phase 1 devices (chosen with the user 2026-11-25, docs/decisions.md). The Pico Plus 2 W
 * brings the RP2350B's extra GPIOs out on two rows of pads inside the headers; which
 * numbers sit there is from Pimoroni's board file (pins.csv lists GP0-22 and GP25-47) and
 * is TO CONFIRM against the board's printed pinout. GP43 (VSYS monitor), GP45 (BOOT) and
 * GP47 (PSRAM CS) are used on the module. On the RP2350B the ADC inputs are GP40-47
 * (GP26-29 are ADC only on the RP2350A).
 */

/* Display: Sharp LS044Q7DH01 memory LCD on its own PIO-driven serial bus (hardware/rev0 block 3,
 * DRAWN). EXTCOMIN comes from the RTC's 1 Hz CLKOUT through 10 kΩ (no GPIO); EXTMODE is tied to
 * the panel's 5 V. The 5 V is a TPS61099 boost (adjustable, (1 MΩ + 1 MΩ) / 470 kΩ: 5.26 V). */
#define LCD_NAME      "ls044"
#define LCD_PANEL_W   320 /* as the spec counts them; turned to portrait by LCD_ROT */
#define LCD_PANEL_H   240
#define LCD_PITCH_UM  284
#define LCD_ROT       MIP_ROT_90 /* how it sits: MIP_ROT_270 if the picture is upside down */
#define LCD_WHITE_ONE true       /* Sharp's sheet does not state the polarity: to check */
#define LCD_SCLK_HZ   2000000    /* the most LCP2111038A Table 6-3-1 allows (1 MHz typical) */
#define LCD_EXTCOMIN(on) clock_rv3032_clkout(on)
#define PIN_LCD_DISP     PORT_XPIN(0) /* DRAWN: the expander's P0, DISP, high = image shown */
#define PIN_LCD_SCLK     8  /* DRAWN: SCLK (PIO) */
#define PIN_LCD_SI       9  /* DRAWN: SI (PIO) */
#define PIN_LCD_SCS      22 /* DRAWN: SCS, active HIGH, a GPIO (the plan had GP20, the card detect's
                             * pin until block 7; the buzzer takes GP20 instead) */
#define PIN_LCD_BOOST_EN PORT_XPIN(1) /* DRAWN: the expander's P1, the panel's 5 V boost, high = on */

/* The front light: 4 white LEDs at the screen's corners in one series string on a TI
 * TPS61160 (CLAUDE.md §8, 2026-11-26): this pin is its CTRL input, high = on, PWM dimming at
 * 5-100 kHz (SLVS791E), under 1 µA once held low for 2.5 ms. A PWM low time under 260 µs
 * never selects its one-wire (EasyScale) mode: at 25 kHz it is at most 40 µs. 10 mA at full
 * duty (20 Ω sense resistor, block 3). */
#define PIN_FRONTLIGHT_PWM  27 /* DRAWN: the TPS61160's CTRL */
#define PIN_FRONTLIGHT_TWIN 41 /* DRAWN: joined to GP27 by 1 kΩ on the module: kept floating */
#define LIGHT_PWM_HZ 25000 /* above hearing, in case the driver's inductor sings */
#define PIN_BUZZER_PWM     20 /* DRAWN (block 10): the magnetic buzzer's MOSFET, PWM slice 2 A */
#define PIN_TOUCH_PENIRQ   2  /* DRAWN: TSC2007 PENIRQ, active low (pulled up inside it); wakes */
#define PIN_KEYPAD_INT     3  /* DRAWN: TCA8418 INT (open drain, 47k pull-up) and the NFC wake's 2N7002 */
/* RV-3032-C7 INT (block 4, DRAWN): on the TCA8418's COL7, below, so it wakes through the keypad's INT. */
#define PIN_BATT_ADC       42 /* DRAWN: the battery divider on GP28, read as ADC2 (GP42) */
#define PIN_BATT_ADC_TWIN  28 /* DRAWN: the edge pin, joined to GP42 by 1 kΩ on the module: kept
                               * an input with no pull, or it would load the divider */
#define PIN_WHEEL_ADC      40 /* DRAWN (block 10): the wheel on GP26, read as ADC0 (GP40) */
#define PIN_WHEEL_ADC_TWIN 26 /* DRAWN: the edge pin, joined to GP40 by 1 kΩ: kept floating */
#define PIN_SENSE_EN       PORT_XPIN(7) /* DRAWN: the expander's P7: the divider's switch + wheel */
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
    X(2, 2, KEY_RIGHT)      \
    X(0, 3, KEY_VOL_UP)     \
    X(1, 3, KEY_VOL_DOWN)   /* DRAWN (block 6): the same positions as gen.py KEYS; power and the volume
                             * keys on the right side, pressed from the edge (user, 2026-12-25) */

/* On the TCA8418 (spare inputs): charger and wireless-charging status, and USB power
 * (BQ25185 STAT1/2 cannot tell "on battery" from "full on USB", SLUSF65B Table 6-2). */
#define TCA_CHG_STAT1 4  /* DRAWN (blocks 2, 6): ROW4, BQ25185 STAT1 (open drain); COL7 until 2026-12-27 */
#define TCA_CHG_STAT2 5  /* DRAWN (blocks 2, 6): ROW5, BQ25185 STAT2 (open drain); COL6 until 2026-12-27 */
#define TCA_VIBRATE   12 /* DRAWN (block 10): COL4, the vibration motor's MOSFET, high = on
                          * (drivers/vibrate_pin.c; pulled down on the board) */
#define TCA_QI_STAT   13 /* DRAWN (block 12): COL5, Qi "power present" (68k/100k from QI_5V, high = on a pad) */
#define TCA_VBUS_DET  7  /* DRAWN (blocks 2, 6): ROW7, USB VBUS through a divider (user, 2026-11-26) */
#define TCA_RTC_INT   15 /* DRAWN: COL7, RV-3032-C7 INT (open drain, active low; the TCA8418's
                          * pull-up holds it, also while the board sleeps). ROW4 until 2026-12-27:
                          * swapped with CHG_STAT1 for routing, as EXP_DET with CHG_STAT2 */


/*
 * What the TCA8418's spare pins do (drivers/keys_tca8418.h). EXP_3V3 is off at the start. The
 * module's INT and the clock's INT are open drain, pulled up here (the module's as before on
 * GP2: an open-drain output does not take power from it). BQ25185 STAT1/2 are open drain: pull-ups on (they sit low only on outside power; the
 * ~105 kΩ internal pull-up is inside the 1 µA leakage budget, SLUSF65B 5.5). The Qi
 * receiver's status and the VBUS divider are driven: no pull-up. All drawn (blocks 2-12).
 */
#define TCA_SPARE_PINS                                                                         \
    {TCA_EXP_PWR_EN, TCA_OUT_LOW}, {TCA_EXP_INT, TCA_STATUS_PULLUP},                           \
        {TCA_CHG_STAT1, TCA_STATUS_PULLUP}, {TCA_CHG_STAT2, TCA_STATUS_PULLUP},                \
        {TCA_QI_STAT, TCA_STATUS}, {TCA_VBUS_DET, TCA_STATUS}, {TCA_RTC_INT, TCA_STATUS_PULLUP}, \
        {TCA_EXP_DET, TCA_STATUS_PULLUP}, {TCA_SD_DET, TCA_STATUS}, {TCA_VIBRATE, TCA_OUT_LOW}

#endif /* PDA_DEVICE_PINS_H */
