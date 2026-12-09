/*
 * power_off_pico.c — turning off on the board: hal_power_off(), hal_power_can_off(),
 * hal_power_resume(), hal_power_wake_cause(), hal_power_doze() (CLAUDE.md Phase 2).
 *
 * "Off" is Pstate with SRAM0 retained (pwr_pstate.c). Waking reboots through main(); the
 * OS's resume record (alarms, the app, background jobs) waits in __persistent_data.
 *
 * Wake sources. powman has four GPIO power-up slots (RP2350 datasheet, POWMAN PWRUP0-3)
 * and one timer alarm; the board has five wake lines:
 *   PENIRQ (GP38, low), keypad INT (GP39, low; also USB VBUS, Qi and the charger through
 *   the TCA8418's queue), RTC INT (GP44, low), module INT (GP2, low), NFC IRQ (GP7, high).
 * Slots 0-2 are always touch, keypad and RTC. Slot 3 is the NFC IRQ while "Wake on NFC
 * tap" is armed, otherwise the module INT: with both wanted, a module can't wake the
 * device (logged). The hardware fix proposed in docs/power.md frees the slot. Timed wakes
 * use both the RTC alarm (accurate, whole minutes, rounded up) and the AON timer alarm
 * (no slot needed; runs from the low-power oscillator, so it may wake early or late: an
 * early wake just goes back off, and the RTC covers a late one).
 *
 * Untested on hardware: the slot levels, the pins' pulls while off, the TCA8418's INT
 * staying low with events queued, and the wake time (< 100 ms target).
 */
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "hardware/gpio.h"
#include "hardware/structs/powman.h"
#include "pico/aon_timer.h"
#include "pico/stdlib.h"

#include "board.h"
#include "hal.h"
#include "pins.h"

#define TAG "pwr"

#define KEEP_MAX   256
#define KEEP_MAGIC 0x4F464631u /* "OFF1" */

typedef struct {
    uint32_t magic;
    uint32_t len;
    int8_t slot_pin[4]; /* the pin in each PWRUP slot, -1 unused */
    uint8_t rtc_slot;   /* the slot holding RTC INT (a timer wake) */
    uint8_t pad[3];
    uint8_t keep[KEEP_MAX];
} off_record_t;

static off_record_t __persistent_data(s_off);
static hal_wake_t s_cause = HAL_WAKE_COLD;
static bool s_cause_read;

static bool dev_present(const char *prefix)
{
    const board_dev_t *d;
    int n = board_probe_results(&d);
    for (int i = 0; i < n; i++) {
        if (!strncmp(d[i].name, prefix, strlen(prefix))) {
            return d[i].status == BOARD_DEV_PRESENT;
        }
    }
    return false;
}

bool hal_power_can_off(void)
{
    /* Only with a way back: the stylus or a button. A bare board stays on. */
    return dev_present("touch") || dev_present("keypad");
}

/* A line already at its waking level would wake it at once (powman wakes on levels). */
static bool line_active(int pin, bool high)
{
    return gpio_get((uint)pin) == high;
}

bool hal_power_off(int64_t wake_rtc, const void *keep, size_t len)
{
    if (!hal_power_can_off() || len > KEEP_MAX) {
        return false;
    }
    int64_t now = hal_rtc_get();
    if (wake_rtc >= 0 && wake_rtc <= now + 1) {
        return false; /* due already: stay on */
    }
    pwr_wake_t w = {0};
    off_record_t *r = &s_off;
    memset(r->slot_pin, -1, sizeof(r->slot_pin));
    r->rtc_slot = 0xFF;
    struct {
        int pin;
        bool high;
        bool want;
    } lines[] = {
        {PIN_TOUCH_PENIRQ, false, dev_present("touch")},
        {PIN_KEYPAD_INT, false, dev_present("keypad")},
        {PIN_RTC_INT, false, dev_present("RTC") && wake_rtc >= 0},
        {-1, false, false}, /* slot 3: NFC or the module, below */
    };
    bool nfc = nfc_pico_sleep_prepare(); /* armed: the chip's wake-up mode is running */
    if (nfc) {
        lines[3].pin = PIN_NFC_IRQ;
        lines[3].high = true;
        lines[3].want = true;
        if (hal_exp_present()) {
            LOG_W(TAG, "Wake on NFC tap takes the module's wake slot (docs/power.md)");
        }
    } else if (hal_exp_present()) {
        lines[3].pin = PIN_EXP_INT;
        lines[3].want = true;
    }
    for (int i = 0; i < 4; i++) {
        if (!lines[i].want) {
            continue;
        }
        if (line_active(lines[i].pin, lines[i].high)) {
            LOG_I(TAG, "GP%d is active; staying on", lines[i].pin);
            return false;
        }
        r->slot_pin[w.npins] = (int8_t)lines[i].pin;
        if (lines[i].pin == PIN_RTC_INT) {
            r->rtc_slot = (uint8_t)w.npins;
        }
        w.pin[w.npins] = (uint8_t)lines[i].pin;
        w.high[w.npins] = lines[i].high;
        w.npins++;
    }
    if (wake_rtc >= 0) {
        /* The RTC alarm matches whole minutes: round up so it can't be in the past. */
        hal_rtc_set_alarm((wake_rtc + 59) / 60 * 60);
        int64_t ms = (wake_rtc - now) * 1000;
        w.alarm_ms = ms > 0x7FFFFFFF ? 0x7FFFFFFF : (uint32_t)ms;
    }
    r->magic = KEEP_MAGIC;
    r->len = (uint32_t)len;
    memcpy(r->keep, keep, len);
    hal_light_set(0);
    lcd_pico_power(false); /* the panel and its 5 V boost (GP30) */
    rtc_pico_extcomin(false);
    int rc = pwr_pstate_until(&w); /* returns only if nothing was stopped */
    LOG_E(TAG, "could not turn off (%d)", rc);
    r->magic = 0;
    lcd_pico_power(true);
    rtc_pico_extcomin(true);
    return false;
}

hal_wake_t hal_power_wake_cause(void)
{
    if (!s_cause_read) {
        s_cause_read = true;
        if (!pwr_woke_from_pstate() || s_off.magic != KEEP_MAGIC) {
            s_cause = HAL_WAKE_COLD;
        } else {
            unsigned src = pwr_last_wake_source(); /* 1-4 = PWRUP0-3, 6 = AON alarm */
            bool timer = src == 6 || (src >= 1 && src <= 4 && src - 1 == s_off.rtc_slot);
            s_cause = timer ? HAL_WAKE_TIMER : HAL_WAKE_USER;
            LOG_I(TAG, "woke: %s (source %u)", timer ? "timer" : "user", src);
        }
    }
    return s_cause;
}

size_t hal_power_resume(void *out, size_t cap)
{
    hal_power_wake_cause();
    off_record_t *r = &s_off;
    if (r->magic != KEEP_MAGIC || !pwr_woke_from_pstate() || r->len > KEEP_MAX || r->len > cap) {
        r->magic = 0;
        return 0;
    }
    size_t n = r->len;
    memcpy(out, r->keep, n);
    r->magic = 0; /* used once */
    return n;
}

void hal_power_doze(bool on)
{
    /* Dozing (a GPS track, a background wake): the screen off, the panel's boost too. */
    lcd_pico_power(!on);
    LOG_I(TAG, "%s", on ? "dozing" : "awake");
}
