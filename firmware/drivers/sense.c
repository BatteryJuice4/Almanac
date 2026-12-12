/* sense.c — see sense.h. Any chip. UNTESTED ON HARDWARE. */
#include "drivers/sense.h"

#include "pins.h"
#include "port.h"

static port_lock_t s_lock;

void sense_start(void)
{
    /* Only the first: its task may be reading already when the next part starts. */
    if (!s_lock) {
        s_lock = port_lock_new();
        port_pin(PIN_SENSE_EN, PORT_LOW);
    }
}

int sense_mv(int pin, int settle_ms)
{
    port_lock(s_lock);
    port_pin(PIN_SENSE_EN, PORT_HIGH);
    port_sleep_ms((unsigned)settle_ms);
    int mv = port_adc_mv(pin);
    port_pin_set(PIN_SENSE_EN, false);
    port_unlock(s_lock);
    return mv;
}
