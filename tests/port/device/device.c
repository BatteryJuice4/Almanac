/* device.c — the test device's built-in GPS receiver. */
#include "drivers/parts_serial.h"
#include "os/exp.h"

const serial_part_t device_serial_parts[] = {
    {.part = {.name = "GPS",
              .features = HAL_FEAT(PDA_FEAT_LOCATION),
              .flags = EXP_FLAG_UART | EXP_FLAG_APP_POWER,
              .baud = 9600,
              .app = "gps"},
     .pwr = 52,
     .settle_ms = 1,
     .irq = 53,
     .unit = 1,
     .tx = 54,
     .rx = 55},
};
const int device_serial_part_count = 1;
