/*
 * pins.h — the single source of truth for GPIO assignments.
 *
 * STATUS: PROVISIONAL (Phase 0). Only the pins needed to probe for breakout boards on the
 * bare Pico 2 W are assigned. The full map is decided with the Rev 0 schematic, and any
 * change here must be made together with the schematic (CLAUDE.md §10 rule 6).
 *
 * Pico 2 W reserved pins (do not assign): GP23, GP24, GP25, GP29 are used by the
 * CYW43439 radio (WL_ON, data, CS, clock). The onboard LED is on the radio, not a GPIO.
 */
#ifndef PDA_BOARD_PINS_H
#define PDA_BOARD_PINS_H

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

#endif /* PDA_BOARD_PINS_H */
