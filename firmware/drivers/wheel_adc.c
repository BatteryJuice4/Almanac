/*
 * wheel_adc.c — the brightness wheel: a thumbwheel potentiometer, powered only while it is
 * read (hal_wheel_level). Any chip.
 *
 * pins.h:
 *   PIN_WHEEL_ADC     adc                   the wheel's middle contact
 *   PIN_SENSE_EN      out                   powers the wheel and the divider, high = on
 *   PIN_WHEEL_ADC_TWIN in?                  a pin joined to PIN_WHEEL_ADC on the board, kept
 *                                           floating (Rev 0: GP26, joined to GP40 by 1 kΩ)
 *
 * A task reads it WHEEL_EVERY_MS apart while awake (CLAUDE.md §2: "a few times a second
 * while awake, never while asleep"), filters it (drivers/wheel.h: dead bands at both ends,
 * hysteresis so it does not flicker between two levels) and posts EVT_WHEEL when the level
 * changes. The wheel is read as a fraction of the sense supply, so its top must be fed from
 * 3V3 through PIN_SENSE_EN (the ADC's reference), not from the battery. A wheel that is not
 * there can't be told from one: a device whose board may be missing says what it needs
 * (PDA_PART_NEEDS).
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/drv.h"
#include "drivers/sense.h"
#include "drivers/wheel.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"

#define WHEEL_STACK     1024 /* bytes */
#define WHEEL_EVERY_MS  250
#define WHEEL_SETTLE_MS 2 /* a 10-100 kΩ wheel with up to 10 nF on the pin: τ ≤ 0.25 ms */
#define WHEEL_VREF_MV   3300

static volatile int s_wheel = -1;

static void wheel_task(void *arg)
{
    (void)arg;
    wheel_t w;
    wheel_reset(&w);
    for (;;) {
        int mv = sense_mv(PIN_WHEEL_ADC, WHEEL_SETTLE_MS);
        if (mv >= 0) {
            int level = wheel_update(&w, mv, WHEEL_VREF_MV);
            if (level != s_wheel) {
                s_wheel = level;
                evt_post_ctl(EVT_WHEEL, 0, (int16_t)level);
            }
        }
        port_sleep_ms(WHEEL_EVERY_MS);
    }
}

static drv_state_t start(void);
const drv_t drv_wheel_adc = {"brightness wheel", start};

static drv_state_t start(void)
{
    sense_start();
#ifdef PIN_WHEEL_ADC_TWIN
    port_pin(PIN_WHEEL_ADC_TWIN, PORT_FLOAT); /* no pull to load the wheel */
#endif
    drv_note(&drv_wheel_adc, "pin %d", PIN_WHEEL_ADC);
    if (!port_task("wheel", wheel_task, NULL, WHEEL_STACK, PORT_PRIO_NORMAL)) {
        return DRV_MISSING;
    }
    return DRV_UNSEEN;
}

int hal_wheel_level(void)
{
    return s_wheel;
}
