/*
 * battery.c — battery percentage from voltage (battery.h).
 *
 * The table is a typical resting-voltage curve for a LiCoO2 cell like the BL-5C at a
 * small load (the device draws tens of mA awake), charged to 4.2 V. 0 % is put at 3.4 V,
 * well above the charger's 3.0 V cut-off (BQ25185 BUVLO, SLUSF65B 5.5): below 3.4 V
 * there is only a few percent left and the voltage falls fast. PROVISIONAL: check
 * against a discharge of the real cell and adjust the points.
 */
#include "os/battery.h"

#include <stdbool.h>

#include <stdint.h>

#include "hal.h"

static const struct {
    int16_t mv;
    int8_t pct;
} k_curve[] = {
    {3400, 0},  {3550, 3},  {3680, 10}, {3740, 20}, {3770, 30}, {3790, 40},
    {3820, 50}, {3870, 60}, {3920, 70}, {3980, 80}, {4060, 90}, {4150, 100},
};
#define CURVE_N ((int)(sizeof(k_curve) / sizeof(k_curve[0])))

int battery_percent_of(int mv, unsigned pwr)
{
    if (mv <= 0) {
        return -1;
    }
    if (pwr & HAL_PWR_FULL) {
        return 100;
    }
    bool charging = (pwr & HAL_PWR_CHARGING) != 0;
    if (charging) {
        mv -= BATTERY_CHARGE_RISE_MV;
    }
    int pct;
    if (mv <= k_curve[0].mv) {
        pct = 0;
    } else if (mv >= k_curve[CURVE_N - 1].mv) {
        pct = 100;
    } else {
        int i = 1;
        while (mv > k_curve[i].mv) {
            i++;
        }
        int m0 = k_curve[i - 1].mv, m1 = k_curve[i].mv;
        int p0 = k_curve[i - 1].pct, p1 = k_curve[i].pct;
        pct = p0 + ((mv - m0) * (p1 - p0) + (m1 - m0) / 2) / (m1 - m0);
    }
    return charging && pct > 99 ? 99 : pct;
}

int battery_percent(void)
{
    return battery_percent_of(hal_battery_mv(), hal_power_source());
}
