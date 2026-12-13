/*
 * vibrate_pin.c — a vibration motor switched by one pin (hal_vibrate). Any chip.
 *
 * pins.h:
 *   PIN_VIBRATE  out                 the motor's transistor, high = on
 *
 * The motor needs a diode across it, and its current (about 80 mA) is the battery's, not the
 * pin's.
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/drv.h"
#include "hal.h"
#include "pins.h"
#include "port.h"

static drv_state_t start(void);
const drv_t drv_vibrate_pin = {"vibration motor", start};

static drv_state_t start(void)
{
    port_pin(PIN_VIBRATE, PORT_LOW);
    drv_note(&drv_vibrate_pin, "pin %d", PIN_VIBRATE);
    return DRV_UNSEEN;
}

void hal_vibrate(bool on)
{
    port_pin_set(PIN_VIBRATE, on);
}
