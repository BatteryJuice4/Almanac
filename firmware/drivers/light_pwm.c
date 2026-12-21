/*
 * light_pwm.c — the front light: a pulse-width output to the LED driver (hal_light_set).
 * Any chip.
 *
 * pins.h:
 *   PIN_FRONTLIGHT_PWM  pwm                 the LED driver's dimming input, high = on
 *   LIGHT_PWM_HZ        value =25000
 *   PIN_FRONTLIGHT_TWIN in?                 a pin joined to the PWM pin on the board, kept
 *                                           floating (Rev 0: GP41, joined to GP27 by 1 kΩ)
 *
 * Duty = level² (the eye sees brightness roughly as the square root of light), the pin
 * driven low while off (CLAUDE.md §3 rule 5).
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/drv.h"
#include "hal.h"
#include "pins.h"
#include "port.h"

static drv_state_t start(void);
const drv_t drv_light_pwm = {"front light", start};

static drv_state_t start(void)
{
    port_pin(PIN_FRONTLIGHT_PWM, PORT_LOW); /* off until the OS sets a level */
#ifdef PIN_FRONTLIGHT_TWIN
    port_pin(PIN_FRONTLIGHT_TWIN, PORT_FLOAT); /* no pull to fight the PWM through 1 kΩ */
#endif
    drv_note(&drv_light_pwm, "PWM pin %d", PIN_FRONTLIGHT_PWM);
    return DRV_UNSEEN;
}

void hal_light_set(int pct)
{
    unsigned p = pct < 0 ? 0 : pct > 100 ? 100 : (unsigned)pct;
    port_pwm(PIN_FRONTLIGHT_PWM, LIGHT_PWM_HZ, p * p * 65535u / 10000u);
}
