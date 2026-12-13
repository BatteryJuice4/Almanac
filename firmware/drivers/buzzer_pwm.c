/*
 * buzzer_pwm.c — a piezo buzzer on one pin: a square wave of the tone's pitch
 * (hal_buzzer). Any chip.
 *
 * pins.h:
 *   PIN_BUZZER_PWM  pwm                 the buzzer, or its transistor; low while silent
 *
 * A passive piezo: one that beeps by itself when given power would only click.
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/drv.h"
#include "hal.h"
#include "pins.h"
#include "port.h"

static drv_state_t start(void);
const drv_t drv_buzzer_pwm = {"buzzer", start};

static drv_state_t start(void)
{
    port_pin(PIN_BUZZER_PWM, PORT_LOW);
    drv_note(&drv_buzzer_pwm, "PWM pin %d", PIN_BUZZER_PWM);
    return DRV_UNSEEN;
}

void hal_buzzer(int hz)
{
    port_pwm(PIN_BUZZER_PWM, hz > 0 ? (uint32_t)hz : 0, hz > 0 ? 32768 : 0);
}
