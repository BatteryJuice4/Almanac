/*
 * pins.h — how esp32s3_trial is wired: the only place where its pin numbers are written.
 *
 * Made by tools/device.py, which chose free pins that can do each job. CHANGE THEM to how
 * your device is really wired, then run `tools/device.py check esp32s3_trial`.
 */
#ifndef PDA_DEVICE_PINS_H
#define PDA_DEVICE_PINS_H

#include <stdbool.h>

#include "drivers/clock_rv3032.h"

/* The I2C bus and what else the chip's port needs */
#define PIN_I2C_INST 0 /* which of the chip's I2C blocks */
#define PIN_I2C_SDA  21
#define PIN_I2C_SCL  38
#define I2C_BAUD_HZ  100000

/* drivers/lcd_sharp.c: Sharp memory LCD (LS044Q7DH01 and its relatives) */
#define LCD_NAME         "ls044" /* the panel's name, for the log */
#define LCD_PANEL_W      320 /* its width, as its spec counts it */
#define LCD_PANEL_H      240
#define LCD_PITCH_UM     284 /* a pixel's size in 1/1000 mm */
#define LCD_ROT          MIP_ROT_90 /* how it sits in the device (MIP_ROT_0, _90...) */
#define LCD_WHITE_ONE    true /* whether a 1 bit is white */
#define LCD_SCLK_HZ      2000000 /* the most its spec allows */
#define LCD_EXTCOMIN(on) clock_rv3032_clkout(on) /* starts and stops its COM inversion clock */
#define PIN_LCD_DISP     39 /* DISP, high = the picture shows */
#define PIN_LCD_SCLK     40 /* SCLK */
#define PIN_LCD_SI       41 /* SI */
#define PIN_LCD_SCS      42 /* SCS, high while sending */
#define PIN_LCD_BOOST_EN 47 /* the switch of the panel's supply, high = on */

/* drivers/clock_rv3032.c: Micro Crystal RV-3032-C7 clock and alarm */
#define I2C_ADDR_RV3032 0x51 /* fixed in the chip */
#define PIN_RTC_INT     15 /* INT, the alarm, active low */

/* drivers/touch_tsc2007.c: resistive touch on a TI TSC2007 */
#define I2C_ADDR_TSC2007 0x48 /* 0x48 to 0x4B, by its A0 and A1 pins */
#define PIN_TOUCH_PENIRQ 16 /* PENIRQ, low while the pen is down */

/* drivers/keys_gpio.c: buttons on the chip's own pins */
#define KEYS_GPIO(X) X(18, KEY_POWER) X(0, KEY_UP) X(3, KEY_DOWN) /* each button to ground */

/* drivers/light_pwm.c: a screen light dimmed by one pin */
#define PIN_FRONTLIGHT_PWM 17 /* the LED driver's dimming input, high = on */
#define LIGHT_PWM_HZ       25000

/* drivers/wheel_adc.c: brightness wheel */
#define PIN_WHEEL_ADC 1 /* the wheel's middle contact */
#define PIN_SENSE_EN  48 /* powers the wheel and the divider, high = on */

/* drivers/modules_conn.c: the expansion connector */
#define PIN_EXP_DET        2 /* grounded by a module (pulled up here) */
#define PIN_EXP_INT        4 /* the module's interrupt, active low (pulled up here) */
#define PIN_EXP_CS         5 /* the module's SPI chip select, active low */
#define PIN_EXP_UART_INST  0 /* which of the chip's UARTs */
#define PIN_EXP_UART_TX    6
#define PIN_EXP_UART_RX    7
#define I2C_ADDR_ID_EEPROM 0x50 /* the module's ID memory */
#define PIN_EXP_PWR_EN     8 /* EXP_3V3's load switch, high = on */
#define EXP_POWER(on)      (port_pin(PIN_EXP_PWR_EN, (on) ? PORT_HIGH : PORT_LOW), true) /* switches EXP_3V3; false: it could not */

/* drivers/card_sd.c: microSD card on SPI */
#define PIN_SD_INST 0 /* which of the chip's SPI blocks */
#define PIN_SD_SCK  9
#define PIN_SD_MOSI 10
#define PIN_SD_MISO 11
#define PIN_SD_CS   12
#define PIN_SD_PWR  13 /* its load switch, high = on */
#define PIN_SD_DET  14 /* the socket's switch, low = a card is in */

#endif
