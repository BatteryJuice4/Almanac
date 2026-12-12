/*
 * power_off.c — turning off (hal_power_off, hal_power_can_off, hal_power_resume,
 * hal_power_wake_cause) on any chip whose port has port_off() (hal/port.h).
 *
 * The parts say what wakes the device (drv_wake_line: pen, buttons, the clock's alarm, the
 * module) and switch themselves off when asked (drv_before_off: display, radio, card). The
 * OS's record of what to open again waits in PORT_KEEP memory while the chip is off; waking
 * starts the firmware from the beginning.
 *
 * Timed wakes use both the clock chip's alarm (accurate; whole minutes, rounded up) and the
 * chip's own timer (needs no line, but may be early or late: an early wake goes back off,
 * and the clock covers a late one).
 */
#include <string.h>

#include "drivers/drv.h"
#include "hal.h"
#include "port.h"
#include "wake.h"

#define TAG "pwr"

#define KEEP_MAGIC 0x4F464632u /* "OFF2" */

typedef struct {
    uint32_t magic;
    uint32_t len;
    int32_t clock_line; /* the line of the clock's alarm, or -1 */
    uint8_t keep[HAL_POWER_KEEP_MAX];
} off_record_t;

static off_record_t PORT_KEEP(s_off);
static hal_wake_t s_cause = HAL_WAKE_COLD;
static bool s_cause_read;

bool hal_power_can_off(void)
{
    /* Only with a way back that the user has: the pen or a button. A bare board stays on. */
    const wake_line_t *l;
    int n = wake_lines(&l);
    for (int i = 0; i < n && port_wake_lines() > 0; i++) {
        if (!l[i].clock && !l[i].now) {
            return true;
        }
    }
    return false;
}

/* The lines that count this time. -1: one is at its waking level, so it would wake at once
 * (a pen on the screen, an alarm not yet answered). */
static int gather(port_wake_line_t *out, int cap, bool timed, int32_t *clock_line)
{
    const wake_line_t *l;
    int n = wake_lines(&l), k = 0;
    *clock_line = -1;
    for (int i = 0; i < n; i++) {
        if ((l[i].clock && !timed) || (l[i].now && !l[i].now())) {
            continue;
        }
        if (port_pin_get(l[i].pin) == l[i].high) {
            LOG_I(TAG, "pin %d is active; staying on", l[i].pin);
            return -1;
        }
        if (k == cap) {
            LOG_W(TAG, "no wake line left for pin %d", l[i].pin);
            continue;
        }
        if (l[i].clock) {
            *clock_line = k;
        }
        out[k++] = (port_wake_line_t){l[i].pin, l[i].high};
    }
    return k;
}

bool hal_power_off(int64_t wake_rtc, const void *keep, size_t len)
{
    if (!hal_power_can_off() || len > HAL_POWER_KEEP_MAX) {
        return false;
    }
    int64_t now = hal_rtc_get();
    if (wake_rtc >= 0 && wake_rtc <= now + 1) {
        return false; /* due already: stay on */
    }
    port_wake_line_t line[WAKE_MAX];
    int cap = port_wake_lines() < WAKE_MAX ? port_wake_lines() : WAKE_MAX;
    if (gather(line, cap, wake_rtc >= 0, &s_off.clock_line) < 0) {
        return false; /* before anything is switched off */
    }
    hal_light_set(0);
    if (!drv_off_prepare()) {
        return false;
    }
    /* Again: arming a part (wake on NFC tap) can have pulled its line. */
    int n = gather(line, cap, wake_rtc >= 0, &s_off.clock_line);
    if (n < 0) {
        drv_off_undo();
        return false;
    }
    uint32_t timer_ms = 0;
    if (wake_rtc >= 0) {
        /* The clock's alarm matches whole minutes: round up so it can't be in the past. */
        hal_rtc_set_alarm((wake_rtc + 59) / 60 * 60);
        int64_t ms = (wake_rtc - now) * 1000;
        timer_ms = ms > 0x7FFFFFFF ? 0x7FFFFFFFu : (uint32_t)ms;
    }
    s_off.magic = KEEP_MAGIC;
    s_off.len = (uint32_t)len;
    memcpy(s_off.keep, keep, len);
    int rc = port_off(line, n, timer_ms); /* returns only if nothing was stopped */
    LOG_E(TAG, "could not turn off (%d)", rc);
    s_off.magic = 0;
    drv_off_undo();
    return false;
}

hal_wake_t hal_power_wake_cause(void)
{
    if (!s_cause_read) {
        s_cause_read = true;
        int by = port_woke_by();
        if (by == PORT_WOKE_COLD || s_off.magic != KEEP_MAGIC) {
            s_cause = HAL_WAKE_COLD;
        } else {
            bool timer = by == PORT_WOKE_TIMER || (by >= 0 && by == s_off.clock_line);
            s_cause = timer ? HAL_WAKE_TIMER : HAL_WAKE_USER;
            LOG_I(TAG, "woke: %s (%d)", timer ? "timer" : "user", by);
        }
    }
    return s_cause;
}

size_t hal_power_resume(void *out, size_t cap)
{
    if (hal_power_wake_cause() == HAL_WAKE_COLD || s_off.magic != KEEP_MAGIC ||
        s_off.len > HAL_POWER_KEEP_MAX || s_off.len > cap) {
        s_off.magic = 0;
        return 0;
    }
    size_t n = s_off.len;
    memcpy(out, s_off.keep, n);
    s_off.magic = 0; /* used once */
    return n;
}
