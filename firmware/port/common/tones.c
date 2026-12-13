/*
 * tones.c — hal_tones(): plays a row of tones on the buzzer and the vibration motor in a
 * small task of its own, so a ringing alarm keeps its rhythm while the OS draws. The task
 * is made with the first tone and sleeps when there is nothing to play.
 */
#include <string.h>

#include "hal.h"
#include "port.h"

#if PDA_HAS_BUZZER || PDA_HAS_VIBRATE

#define TAG         "tones"
#define TONES_STACK 1536

typedef struct {
    hal_tone_t t[HAL_TONES_MAX];
    int n, times;
} row_t;

static row_t s_next; /* what to play now; guarded by port_critical */
static port_sem_t s_new;

static void tones_task(void *arg)
{
    (void)arg;
    for (;;) {
        hal_buzzer(0);
        hal_vibrate(false);
        port_sem_take(s_new, PORT_FOREVER);
        bool again = true;
        while (again) {
            again = false;
            uint32_t st = port_critical_enter();
            row_t r = s_next;
            port_critical_exit(st);
            for (int k = 0; k < r.times && !again; k++) {
                for (int i = 0; i < r.n && !again; i++) {
                    hal_buzzer(r.t[i].hz);
                    hal_vibrate(r.t[i].shake);
                    again = port_sem_take(s_new, r.t[i].ms); /* something else to play */
                }
            }
        }
    }
}

void hal_tones(const hal_tone_t *t, int n, int times)
{
    if (!s_new) {
        if (n <= 0) {
            return;
        }
        s_new = port_sem_new();
        if (!s_new || !port_task("tones", tones_task, NULL, TONES_STACK, PORT_PRIO_HIGH)) {
            LOG_E(TAG, "no room for the task");
            return;
        }
    }
    n = n < 0 ? 0 : n > HAL_TONES_MAX ? HAL_TONES_MAX : n;
    uint32_t st = port_critical_enter();
    if (n) {
        memcpy(s_next.t, t, (size_t)n * sizeof(*t));
    }
    s_next.n = n;
    s_next.times = n ? times : 0;
    port_critical_exit(st);
    port_sem_give(s_new);
}

#else

void hal_tones(const hal_tone_t *t, int n, int times)
{
    (void)t;
    (void)n;
    (void)times;
}

#endif
