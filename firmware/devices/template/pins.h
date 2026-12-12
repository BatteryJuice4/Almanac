/*
 * pins.h — how this device is wired: the only place where pin numbers are written. Only the
 * parts in device.cmake need theirs; the top of each part's file in drivers/ lists them.
 * devices/rev0/pins.h has one of everything.
 */
#ifndef PDA_DEVICE_PINS_H
#define PDA_DEVICE_PINS_H

/* The I2C bus: always needed (it costs nothing until something asks for it). */
#define PIN_I2C_SDA  4
#define PIN_I2C_SCL  5
#define PIN_I2C_INST 0 /* i2c0 */
#define I2C_BAUD_HZ  100000

/* drivers/card_sd.c */
#define PIN_SD_INST 0 /* spi0 */
#define PIN_SD_MISO 16
#define PIN_SD_CS   17
#define PIN_SD_SCK  18
#define PIN_SD_MOSI 19
#define PIN_SD_DET  20 /* the socket's switch to ground; none: #define PDA_SD_NO_DETECT */
#define PIN_SD_PWR  21 /* the card's load switch, high = on */

/* drivers/keys_gpio.c: X(pin, key), each button to ground. */
#define KEYS_GPIO(X)  \
    X(6, KEY_POWER)   \
    X(7, KEY_UP)      \
    X(8, KEY_DOWN)

#endif
