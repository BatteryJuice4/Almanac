/*
 * parts_serial.h — parts soldered into the device that talk over a UART or I2C just as the
 * module of the same kind would: a GPS receiver (NMEA), a modem (AT commands), a fingerprint
 * reader, the sensors (docs/porting.md "A GPS that is built in"). The device lists them in
 * its device.c; nothing else is needed, the OS's services find them by their features.
 */
#ifndef PDA_PARTS_SERIAL_H
#define PDA_PARTS_SERIAL_H

#include "hal.h"

#define NO_PIN (-1)

typedef struct {
    hal_part_t part;
    int pwr;          /* its load switch's enable, high = on, or NO_PIN: always on */
    int settle_ms;    /* after switching it on */
    int irq;          /* its interrupt line, active low, or NO_PIN */
    int unit, tx, rx; /* its UART (with part.baud) */
} serial_part_t;

extern const serial_part_t device_serial_parts[];
extern const int device_serial_part_count; /* 4 at most */

#endif
