/* lowbatt.c — see lowbatt.h. */
#include "os/lowbatt.h"

#include <stdio.h>

#include "hal.h"
#include "os/battery.h"
#include "os/notify.h"
#include "os/os.h"
#include "os/sounds.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/form.h"

#define TAG "lowbatt"

static lowbatt_t s_told;
static bool s_again;        /* it was empty before turning off, and still is */
static uint64_t s_empty_at; /* hal_time_ms() when it must be off; 0 = not empty */

static bool outside_power(void)
{
    return (hal_power_source() & (HAL_PWR_USB | HAL_PWR_WIRELESS)) != 0;
}

lowbatt_t lowbatt_step(int percent, bool outside, lowbatt_t told)
{
    static const int8_t k_at[] = {100, LOWBATT_LOW, LOWBATT_VERY, LOWBATT_EMPTY};
    if (outside) {
        return LOWBATT_OK;
    }
    if (percent < 0) {
        return told; /* no reading: nothing new */
    }
    while (told > LOWBATT_OK && percent >= k_at[told] + LOWBATT_HYST) {
        told--;
    }
    while (told < LOWBATT_TOLD_EMPTY && percent <= k_at[told + 1]) {
        told++;
    }
    return told;
}

void lowbatt_init(void)
{
    s_told = LOWBATT_OK;
    s_again = false;
    s_empty_at = 0;
}

/* The countdown alone, without telling anybody: it runs while an alarm rings, too. */
static void count_down(int pct)
{
    if (s_told != LOWBATT_TOLD_EMPTY) {
        s_empty_at = 0;
        s_again = false;
    } else if (!s_empty_at && pct >= 0) {
        s_empty_at = hal_time_ms() + (s_again ? LOWBATT_AGAIN_MS : LOWBATT_GRACE_MS);
    }
}

void lowbatt_check(void)
{
    int pct = battery_percent();
    lowbatt_t was = s_told, now = lowbatt_step(pct, outside_power(), was);
    s_told = now; /* before any dialog: its loop comes back here */
    count_down(pct);
    bool again = s_again && pct >= 0; /* turned on while still empty: say why it goes off */
    if (again) {
        s_again = false; /* once */
    }
    if (now <= was && !again) {
        return;
    }
    LOG_W(TAG, "battery at %d%%", pct);
    char text[NOTIFY_TEXT];
    if (now == LOWBATT_TOLD_EMPTY) {
        snprintf(text, sizeof(text), tr("The battery is empty. Almanac turns off %s, with everything saved. Please charge it."),
                 again ? tr("now") : tr("in a minute"));
    } else {
        snprintf(text, sizeof(text), tr("%d%% is left. Please charge Almanac%s."), pct,
                 now == LOWBATT_TOLD_VERY ? tr(" now") : tr(" soon"));
    }
    if (now != LOWBATT_TOLD_EMPTY) {
        notify_post("settings", tr("Battery low"), text);
    }
    snd_play(PDA_SOUND_MESSAGE);
    if (now >= LOWBATT_TOLD_VERY) {
        ui_alert(UI_ALERT_WARNING, now == LOWBATT_TOLD_EMPTY ? "Battery Empty" : "Battery Low", text,
                 "OK"); /* (nothing shows while the screen is off) */
    }
}

int32_t lowbatt_off_wait(void)
{
    if (s_again && !s_empty_at) {
        int pct = battery_percent();
        if (lowbatt_step(pct, outside_power(), s_told) == LOWBATT_TOLD_EMPTY) {
            count_down(pct);
        }
    }
    if (!s_empty_at) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    return now >= s_empty_at ? 0 : (int32_t)(s_empty_at - now);
}

bool lowbatt_saving(void)
{
    return s_told >= LOWBATT_TOLD_VERY;
}

int lowbatt_keep(void)
{
    return (int)s_told;
}

void lowbatt_restore(int told)
{
    s_told = told >= LOWBATT_OK && told <= LOWBATT_TOLD_EMPTY ? (lowbatt_t)told : LOWBATT_OK;
    s_again = s_told == LOWBATT_TOLD_EMPTY;
}
