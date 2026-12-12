/*
 * drv.c — finding and starting the device's parts, and the lists they put themselves on
 * (drivers/drv.h). On a bare board nearly everything is missing: that is expected, and the
 * OS runs all the same.
 */
#include "drivers/drv.h"

#include <stdarg.h>
#include <stdio.h>

#include "hal.h"
#include "port.h"
#include "wake.h"

#define TAG "parts"

static drv_state_t s_state[DRV_MAX];
static char s_note[DRV_MAX][48];

static int find(const drv_t *d)
{
    for (int i = 0; i < device_drv_count && i < DRV_MAX; i++) {
        if (device_drvs[i].drv == d) {
            return i;
        }
    }
    return -1;
}

const char *drv_state_name(drv_state_t s)
{
    static const char *const names[] = {"present", "MISSING", "not detectable", "not fitted"};
    return (unsigned)s < 4 ? names[s] : "?";
}

bool drv_present(const drv_t *d)
{
    int i = find(d);
    return i >= 0 && s_state[i] == DRV_PRESENT;
}

const char *drv_info(int i, drv_state_t *state, const char **note)
{
    if (i < 0 || i >= device_drv_count || i >= DRV_MAX) {
        return NULL;
    }
    *state = s_state[i];
    *note = s_note[i];
    return device_drvs[i].drv->name;
}

void drv_set_state(const drv_t *d, drv_state_t s)
{
    int i = find(d);
    if (i >= 0) {
        s_state[i] = s;
    }
}

void drv_note(const drv_t *d, const char *fmt, ...)
{
    int i = find(d);
    if (i >= 0) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(s_note[i], sizeof(s_note[i]), fmt, ap);
        va_end(ap);
    }
}

int drv_start_all(void)
{
    int missing = 0;
    for (int i = 0; i < device_drv_count && i < DRV_MAX; i++) {
        s_state[i] = DRV_OFF; /* until it has started: a later one can't `need` it yet */
    }
    for (int i = 0; i < device_drv_count && i < DRV_MAX; i++) {
        const drv_use_t *u = &device_drvs[i];
        if (u->needs && !drv_present(u->needs)) {
            snprintf(s_note[i], sizeof(s_note[i]), "needs the %s", u->needs->name);
        } else {
            s_state[i] = u->drv->start ? u->drv->start() : DRV_PRESENT;
        }
        if (s_state[i] == DRV_MISSING) {
            missing++;
            LOG_W(TAG, "%-26s %-15s (%s)", u->drv->name, drv_state_name(s_state[i]), s_note[i]);
        } else {
            LOG_I(TAG, "%-26s %-15s (%s)", u->drv->name, drv_state_name(s_state[i]), s_note[i]);
        }
    }
    return missing;
}

static uint8_t s_own[128 / 8];

bool drv_i2c_there(uint8_t addr)
{
    s_own[(addr & 0x7F) / 8] |= (uint8_t)(1u << (addr % 8));
    return port_i2c_there(addr);
}

bool drv_i2c_own(uint8_t addr)
{
    return s_own[(addr & 0x7F) / 8] >> (addr % 8) & 1;
}

/* ---- Turning off ------------------------------------------------------------------------ */

static wake_line_t s_line[WAKE_MAX];
static int s_lines;
static bool (*s_hook[OFF_HOOKS])(bool off);
static int s_hooks, s_run;

void drv_wake_line(int pin, bool high, bool clock, bool (*now)(void))
{
    if (s_lines < WAKE_MAX) {
        s_line[s_lines++] = (wake_line_t){pin, high, clock, now};
    } else {
        LOG_E(TAG, "no room for the wake line on pin %d", pin);
    }
}

int wake_lines(const wake_line_t **out)
{
    *out = s_line;
    return s_lines;
}

void drv_before_off(bool (*fn)(bool off))
{
    if (s_hooks < OFF_HOOKS) {
        s_hook[s_hooks++] = fn;
    } else {
        LOG_E(TAG, "no room to be told about turning off");
    }
}

/* The last to sign up goes first, so the radio (the first, and slow to come back) is
 * stopped only when nobody else says no. */
bool drv_off_prepare(void)
{
    for (s_run = s_hooks - 1; s_run >= 0; s_run--) {
        if (!s_hook[s_run](true)) {
            drv_off_undo(); /* this one too: it may have started to */
            return false;
        }
    }
    s_run = 0;
    return true;
}

void drv_off_undo(void)
{
    for (; s_run < s_hooks; s_run++) {
        s_hook[s_run](false);
    }
}
