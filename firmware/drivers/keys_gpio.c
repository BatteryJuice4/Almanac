/*
 * keys_gpio.c — buttons straight on the chip's pins, each to ground. Any chip.
 *
 * pins.h:
 *   KEYS_GPIO(X)      keys                  X(pin, key) for each button, eight at most
 *   PIN_KEYS_WAKE     wake?                 a line that goes low with any button
 *
 * Each button's pin has its pull-up here and wakes the device, as far as the chip has wake
 * lines (port_wake_lines). With more buttons than that, join them with diodes into one
 * PIN_KEYS_WAKE, and that line is watched instead.
 *
 * A task sleeps until a pin changes, then looks at all of them every DEBOUNCE_MS until they
 * have been still for STILL looks; nothing runs while no button is touched.
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/drv.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"

#define DEBOUNCE_MS 5
#define STILL       3

static const struct {
    uint8_t pin;
    uint8_t key; /* evt_key_t */
} s_keys[] = {
#define ONE(p, k) {(p), (k)},
    KEYS_GPIO(ONE)
#undef ONE
};
#define KEYS (sizeof(s_keys) / sizeof(s_keys[0]))
_Static_assert(KEYS <= 8, "keys_gpio.c: eight buttons at most");

static port_sem_t s_changed;

static void pin_changed(int pin)
{
    (void)pin;
    port_sem_give(s_changed);
}

static void keys_task(void *arg)
{
    (void)arg;
    unsigned down = 0; /* as the OS was told */
    for (;;) {
        unsigned was = ~0u, now = 0;
        for (int still = 0; still < STILL;) {
            now = 0;
            for (unsigned i = 0; i < KEYS; i++) {
                now |= port_pin_get(s_keys[i].pin) ? 0u : 1u << i;
            }
            still = now == was ? still + 1 : 0;
            was = now;
            port_sleep_ms(DEBOUNCE_MS);
        }
        for (unsigned i = 0; i < KEYS; i++) {
            if ((now ^ down) >> i & 1u) {
                evt_post_key(now >> i & 1u ? EVT_KEY_DOWN : EVT_KEY_UP, (evt_key_t)s_keys[i].key);
            }
        }
        down = now;
        port_sem_take(s_changed, PORT_FOREVER); /* also if one changed since the last look */
    }
}

static drv_state_t start(void);
const drv_t drv_keys_gpio = {"buttons", start};

static drv_state_t start(void)
{
    s_changed = port_sem_new();
    for (unsigned i = 0; i < KEYS; i++) {
        port_pin(s_keys[i].pin, PORT_PULLUP);
        port_pin_watch(s_keys[i].pin, PORT_FALLS | PORT_RISES, pin_changed);
        port_pin_watch_on(s_keys[i].pin, true);
#ifndef PIN_KEYS_WAKE
        drv_wake_line(s_keys[i].pin, false, false, NULL);
#endif
    }
#ifdef PIN_KEYS_WAKE
    port_pin(PIN_KEYS_WAKE, PORT_PULLUP);
    drv_wake_line(PIN_KEYS_WAKE, false, false, NULL);
#endif
    port_spin_us(50); /* the pull-ups settle */
    drv_note(&drv_keys_gpio, "%u on pins", (unsigned)KEYS);
    return s_changed && port_task("keys", keys_task, NULL, 1536, PORT_PRIO_HIGH) ? DRV_UNSEEN
                                                                                 : DRV_MISSING;
}
