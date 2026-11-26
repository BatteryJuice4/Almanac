/*
 * touchcal.c — the touch-screen calibration (see touchcal.h).
 */
#include "os/touchcal.h"

#include <stdio.h>
#include <stdlib.h>

#include "hal.h"
#include "os/cfg.h"

#define KEY "touch.cal"

/* The targets: 10 % in from the top left, 90 % across at mid-height, 90 % down in the
 * middle. Spread over the whole panel so the mapping is accurate everywhere. */
void touchcal_target(int i, int *x, int *y)
{
    const hal_lcd_info_t *p = hal_lcd_info();
    static const int fx[TOUCHCAL_POINTS] = {10, 90, 50}, fy[TOUCHCAL_POINTS] = {10, 50, 90};
    *x = p->width * fx[i] / 100;
    *y = p->height * fy[i] / 100;
}

static bool plausible(const int32_t r[6])
{
    for (int i = 0; i < 6; i++) {
        if (r[i] < 0 || r[i] > HAL_TOUCH_RAW_MAX) {
            return false;
        }
    }
    /* The targets make a triangle of 24 % of the panel (twice that, the cross product
     * below, is 48 %). Taps on the three targets cover at least a third of that in raw
     * units, whatever the panel's orientation or how much of the raw range it uses; taps
     * on one spot or along a line give far less. */
    int64_t area2 = (int64_t)(r[2] - r[0]) * (r[5] - r[1]) - (int64_t)(r[4] - r[0]) * (r[3] - r[1]);
    int64_t full = (int64_t)(HAL_TOUCH_RAW_MAX + 1) * (HAL_TOUCH_RAW_MAX + 1);
    return llabs(area2) >= full * 16 / 100;
}

static bool apply(const int32_t raw[6])
{
    int32_t px[6];
    for (int i = 0; i < TOUCHCAL_POINTS; i++) {
        int x, y;
        touchcal_target(i, &x, &y);
        px[2 * i] = x;
        px[2 * i + 1] = y;
    }
    return plausible(raw) && hal_touch_set_cal(raw, px);
}

static bool parse(int32_t raw[6])
{
    const char *s = cfg_get_str(KEY, NULL);
    if (!s) {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        char *end;
        long v = strtol(s, &end, 10);
        if (end == s) {
            return false;
        }
        raw[i] = (int32_t)v;
        s = end;
    }
    return true;
}

bool touchcal_load(void)
{
    int32_t raw[6];
    return parse(raw) && apply(raw);
}

bool touchcal_needed(void)
{
    int32_t raw[6];
    return hal_touch_needs_cal() && !(parse(raw) && plausible(raw));
}

bool touchcal_save(const int32_t raw[6])
{
    if (!apply(raw)) {
        return false;
    }
    char s[CFG_STR_MAX];
    unsigned v[6];
    for (int i = 0; i < 6; i++) {
        v[i] = (unsigned)raw[i] & 0xFFFu; /* 0..4095, checked by apply() */
    }
    snprintf(s, sizeof(s), "%u %u %u %u %u %u", v[0], v[1], v[2], v[3], v[4], v[5]);
    cfg_set_str(KEY, s);
    cfg_save(); /* a lost calibration leaves the screen unusable: write it now */
    return true;
}
