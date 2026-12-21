/*
 * torch_pwm.c — the flashlight and photo flash (hal_torch_*): a white flash LED on a small flash
 * driver such as SG Micro's SGM3140 or Awinic's AW3641 (docs/phone.md "Flashlight"). Any chip.
 *
 * pins.h:
 *   PIN_TORCH_PWM    pwm                 the driver's torch (movie mode) input, high = on
 *   PIN_TORCH_FLASH  out                 the driver's flash input, high = flash
 *   TORCH_PWM_HZ     value =20000
 *
 * The torch's brightness is the pulse width on its input, duty = level² as for the front light.
 * The flash current is set by the driver's resistor, and the driver ends a flash by itself after
 * its safe time: check both, and whether its torch input takes a fast PWM (some count pulses for
 * their levels instead), in the chosen part's datasheet. Both pins low while off (CLAUDE.md §3
 * rule 5).
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/drv.h"
#include "hal.h"
#include "pins.h"
#include "port.h"

static drv_state_t start(void);
const drv_t drv_torch_pwm = {"flashlight", start};

static drv_state_t start(void)
{
    port_pin(PIN_TORCH_PWM, PORT_LOW);
    port_pin(PIN_TORCH_FLASH, PORT_LOW);
    drv_note(&drv_torch_pwm, "pins %d and %d", PIN_TORCH_PWM, PIN_TORCH_FLASH);
    return DRV_UNSEEN;
}

bool hal_torch_present(void)
{
    return true;
}

void hal_torch_set(int pct)
{
    unsigned p = pct < 0 ? 0 : pct > 100 ? 100 : (unsigned)pct;
    port_pwm(PIN_TORCH_PWM, TORCH_PWM_HZ, p * p * 65535u / 10000u);
}

void hal_torch_flash(bool on)
{
    port_pin(PIN_TORCH_FLASH, on ? PORT_HIGH : PORT_LOW); /* (an output again after turning off) */
}
