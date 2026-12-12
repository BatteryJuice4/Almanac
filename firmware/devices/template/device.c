/*
 * device.c — what only this device needs. May be left out.
 *
 * Here: an example of a GPS receiver that is built in. Add parts_serial to PDA_PARTS
 * (device.cmake) and set the numbers right: the GPS app, Maps and everything else that asks
 * for a location then finds it, with no other code. The features are PDA_FEAT_* (pda.h); the
 * part must speak what the module of its kind speaks (docs/porting.md).
 */
#include "drivers/parts_serial.h"
#include "os/exp.h"

const serial_part_t device_serial_parts[] = {
    {.part = {.name = "GPS",
              .features = HAL_FEAT(PDA_FEAT_LOCATION),
              .flags = EXP_FLAG_UART | EXP_FLAG_APP_POWER, /* power only while it is used */
              .baud = 9600,
              .app = "gps"},
     .pwr = 22, /* its load switch */
     .settle_ms = 50,
     .irq = NO_PIN,
     .unit = 1, /* uart1 */
     .tx = 36,
     .rx = 37},
};
const int device_serial_part_count = sizeof(device_serial_parts) / sizeof(device_serial_parts[0]);
