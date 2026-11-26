/*
 * light_pico.c — the front light (PWM on PIN_FRONTLIGHT_PWM) and the brightness wheel
 * (a thumbwheel potentiometer on PIN_WHEEL_ADC, powered through PIN_SENSE_EN only while
 * it is read): hal_light_set, hal_wheel_level.
 *
 * Wheel: a task reads it WHEEL_EVERY_MS apart while awake (§2: "a few times a second
 * while awake, never while asleep"), filters it (drivers/wheel.h: dead bands at both
 * ends, hysteresis so it does not flicker between two levels) and posts EVT_WHEEL when
 * the level changes. The wheel is read as a fraction of the sense supply, so its top
 * must be fed from 3V3 through PIN_SENSE_EN (the ADC's reference), not from the battery.
 * Like the battery divider it is on the Rev 0 carrier: without the carrier's TCA8418 it
 * is not read (the pin floats on a bare Pico Plus 2 W) and hal_wheel_level() is -1.
 *
 * Light: LIGHT_PWM_HZ, duty = level² (the eye sees brightness roughly as the square root
 * of light), the pin driven low while off (§3 rule 5). Rev 0's light is 4 white LEDs at
 * the screen's corners in one series string on a TI TPS61160 (§8, 2026-11-26): this pin
 * is its CTRL input, high = on, PWM dimming at 5-100 kHz (SLVS791), under 1 µA while held
 * low. Its CTRL start-up timing (PWM mode, not its one-wire mode) is to check at the
 * schematic.
 *
 * Phase 2: hal_power_off must stop the task's reads with the rest (they would wake the
 * chip four times a second).
 *
 * UNTESTED ON HARDWARE.
 */
#include "FreeRTOS.h"
#include "board.h"
#include "drivers/wheel.h"
#include "hal.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "os/evt.h"
#include "pins.h"
#include "task.h"

#define TAG "light"

#define WHEEL_STACK     256 /* words */
#define WHEEL_PRIO      (tskIDLE_PRIORITY + 2)
#define WHEEL_EVERY_MS  250
#define WHEEL_SETTLE_MS 2 /* a 10-100 kΩ wheel with up to 10 nF on the pin: τ ≤ 0.25 ms */
#define WHEEL_VREF_MV   3300

#define LIGHT_PWM_HZ 25000 /* above hearing, in case the driver's inductor sings */

static volatile int s_wheel = -1;
static uint s_slice, s_wrap;
static bool s_pwm_on;

static void wheel_task(void *arg)
{
    (void)arg;
    wheel_t w;
    wheel_reset(&w);
    for (;;) {
        int mv = board_sense_mv(PIN_WHEEL_ADC, WHEEL_SETTLE_MS);
        if (mv >= 0) {
            int level = wheel_update(&w, mv, WHEEL_VREF_MV);
            if (level != s_wheel) {
                s_wheel = level;
                evt_post_ctl(EVT_WHEEL, 0, (int16_t)level);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(WHEEL_EVERY_MS));
    }
}

bool light_pico_init(bool carrier)
{
    gpio_init(PIN_FRONTLIGHT_PWM); /* off until the OS sets a level */
    gpio_put(PIN_FRONTLIGHT_PWM, 0);
    gpio_set_dir(PIN_FRONTLIGHT_PWM, GPIO_OUT);
    s_slice = pwm_gpio_to_slice_num(PIN_FRONTLIGHT_PWM);
    s_wrap = clock_get_hz(clk_sys) / LIGHT_PWM_HZ - 1;
    pwm_config c = pwm_get_default_config();
    pwm_config_set_wrap(&c, s_wrap);
    pwm_init(s_slice, &c, false);
    if (!carrier) {
        return false; /* no wheel; the light still works if fitted */
    }
    adc_gpio_init(PIN_WHEEL_ADC); /* adc_init: power_pico_init */
    if (xTaskCreate(wheel_task, "wheel", WHEEL_STACK, NULL, WHEEL_PRIO, NULL) != pdPASS) {
        LOG_E(TAG, "no memory for the wheel task");
        return false;
    }
    return true;
}

int hal_wheel_level(void)
{
    return s_wheel;
}

void hal_light_set(int pct)
{
    pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    if (pct == 0) {
        if (s_pwm_on) {
            pwm_set_enabled(s_slice, false);
            gpio_set_function(PIN_FRONTLIGHT_PWM, GPIO_FUNC_SIO); /* driven low */
            s_pwm_on = false;
        }
        return;
    }
    pwm_set_gpio_level(PIN_FRONTLIGHT_PWM,
                       (uint16_t)((s_wrap + 1) * (uint32_t)(pct * pct) / 10000u));
    if (!s_pwm_on) {
        gpio_set_function(PIN_FRONTLIGHT_PWM, GPIO_FUNC_PWM);
        pwm_set_enabled(s_slice, true);
        s_pwm_on = true;
    }
}
