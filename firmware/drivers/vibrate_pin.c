/*
 * vibrate_pin.c — a vibration motor switched by one pin (hal_vibrate). Any chip.
 *
 * pins.h:
 *   PIN_VIBRATE  out  !TCA_VIBRATE   the motor's transistor, high = on
 *   TCA_VIBRATE  tca?                or that transistor on a TCA8418 spare pin (Rev 0's COL4),
 *                                    written over I2C from the tones task (never an interrupt)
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
#ifdef TCA_VIBRATE
#include "drivers/keys_tca8418.h"
#endif

static drv_state_t start(void);
const drv_t drv_vibrate_pin = {"vibration motor", start};

#ifdef TCA_VIBRATE
static bool s_on; /* the tones task says "off" often: only a change goes over I2C */

static drv_state_t start(void)
{
    drv_note(&drv_vibrate_pin, "TCA8418 pin %d", TCA_VIBRATE); /* low from TCA_SPARE_PINS */
    return DRV_UNSEEN;
}

void hal_vibrate(bool on)
{
    if (on != s_on && keys_tca8418_out(TCA_VIBRATE, on)) {
        s_on = on;
    }
}
#else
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
#endif
