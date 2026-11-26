/*
 * rtc_pico.c — the wall clock and alarm of hal.h on the RV-3032-C7, through our driver
 * (third_party/rv3032-driver, MIT) on the shared I2C bus (board/i2c_pico.c).
 *
 * UNTESTED ON HARDWARE. Without the chip (the bare Pico Plus 2 W) the clock counts from
 * boot as before, and alarms are left to the OS's own timeouts.
 *
 * Reading: the chip is read at boot, after hal_rtc_set and then once a minute; in between
 * the time is the last reading plus the microsecond timer, so hal_rtc_get costs no I2C.
 * The hundredths register makes a reading good to ~10 ms.
 *
 * Configuration (stored in the chip's EEPROM on first boot, rewritten only if it differs):
 *   - CLKOUT 1 Hz, **off at power-on**: it is the display's EXTCOMIN (lcd_pico.c), which
 *     must not run while the panel is unpowered (CLAUDE.md §3 rule 5). As delivered the
 *     chip runs 32.768 kHz from power-on, so a fresh chip does that until its first boot.
 *   - Daily EEPROM refresh off, so CLKOUT stays as lcd_pico.c sets it.
 *   - Backup: a Seiko CPH3225A supercap (11 mF, 3.3 V max) on VBACKUP (docs/decisions.md
 *     2026-11-25). Direct Switching Mode (switch when VDD < VBACKUP); the trickle charger
 *     charges it from VDD through the chip's Schottky diode (~3.05 V from 3.3 V, under its
 *     rating) and 7 kΩ (~0.45 mA at first, full in a few minutes). Never the charge-pump
 *     modes: 4.5 V would destroy it. The planned replacement, a Seiko MS621R rechargeable
 *     cell (charge 2.8–3.3 V), would keep this setting once Seiko's charging resistor is
 *     confirmed.
 *
 * Alarm: the chip matches minute, hour and day of month only. hal_rtc_set_alarm programs
 * the minute that contains the alarm time, so it can fire up to 59 s early (and a month
 * early when more than a month away); the OS checks the time when it wakes and re-arms.
 * INT (PIN_RTC_INT) becomes a wake source with Phase 2's power-off.
 */
#include "FreeRTOS.h"
#include "board.h"
#include "hal.h"
#include "pico/time.h"
#include "pins.h"
#include "rv3032.h"
#include "task.h"

#define TAG          "rtc"
#define RESYNC_US    (60ull * 1000000ull)
#define RTC_BACKUP    RV3032_BSM_DSM
#define RTC_TRICKLE   RV3032_TCM_VDD /* from VDD through a Schottky (DSM): ~3.05 V */
#define RTC_TRICKLE_R RV3032_TCR_7K

static int i2c_cb(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                  size_t nrx)
{
    (void)ctx;
    return board_i2c_xfer(addr, tx, ntx, rx, nrx);
}

static void delay_cb(void *ctx, unsigned ms)
{
    (void)ctx;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(ms) ? pdMS_TO_TICKS(ms) : 1);
    } else {
        sleep_ms(ms);
    }
}

static const rv3032_bus_t s_bus = {NULL, i2c_cb, delay_cb};
static rv3032_t s_rtc = {&s_bus};
static bool s_present;

/* The clock: at time_us_64() == s_mark_us it was s_mark_ms (Unix milliseconds). */
static int64_t s_mark_ms;
static uint64_t s_mark_us;

static void set_mark(int64_t ms, uint64_t us)
{
    taskENTER_CRITICAL();
    s_mark_ms = ms;
    s_mark_us = us;
    taskEXIT_CRITICAL();
}

/* Read the chip and move the mark there. */
static bool resync(void)
{
    rv3032_time_t t;
    uint64_t us = time_us_64();
    int e = rv3032_get_time(&s_rtc, &t);
    if (e) {
        LOG_W(TAG, "read failed (%d); keeping the timer's count", e);
        set_mark(s_mark_ms + (int64_t)((us - s_mark_us) / 1000u), us); /* retry in a minute */
        return false;
    }
    set_mark(rv3032_to_unix(&t) * 1000 + t.hundredths * 10, us);
    return true;
}

bool rtc_pico_init(void)
{
    s_present = rv3032_probe(&s_rtc) != RV3032_E_BUS;
    if (!s_present) {
        return false;
    }
    rv3032_config_t c = rv3032_config_default;
    c.backup = RTC_BACKUP;
    c.trickle = RTC_TRICKLE;
    c.trickle_r = RTC_TRICKLE_R;
    c.clkout_freq = RV3032_CLKOUT_1HZ;
    c.clkout_at_por = false;
    c.auto_refresh = false;
    int e = rv3032_configure(&s_rtc, &c, true);
    if (e) {
        LOG_E(TAG, "configuration failed (%d)", e);
    }
    bool lost = false;
    rv3032_time_lost(&s_rtc, &lost);
    if (lost) {
        LOG_W(TAG, "the clock lost power: time not valid until it is set");
    }
    uint8_t tl = 0;
    if (!rv3032_read(&s_rtc, RV3032_REG_TEMP_LSB, &tl, 1) && (tl & RV3032_TL_BSF)) {
        LOG_I(TAG, "ran from the backup supply while off");
        uint8_t clr = (uint8_t)~RV3032_TL_BSF;
        rv3032_write(&s_rtc, RV3032_REG_TEMP_LSB, &clr, 1);
    }
    if (!resync()) {
        s_present = false;
        return false;
    }
    int16_t temp = 0;
    rv3032_temperature(&s_rtc, &temp);
    LOG_I(TAG, "RV-3032-C7 at %lld, %d C", (long long)(s_mark_ms / 1000), temp / 16);
    return true;
}

bool rtc_pico_extcomin(bool on)
{
    return s_present && rv3032_clkout(&s_rtc, on) == RV3032_OK;
}

int64_t hal_rtc_get(void)
{
    uint64_t us = time_us_64();
    if (s_present && us - s_mark_us >= RESYNC_US) {
        resync();
        us = time_us_64();
    }
    taskENTER_CRITICAL();
    int64_t ms = s_mark_ms + (int64_t)((us - s_mark_us) / 1000u);
    taskEXIT_CRITICAL();
    return ms >= 0 ? ms / 1000 : (ms - 999) / 1000;
}

void hal_rtc_set(int64_t seconds)
{
    if (s_present) {
        rv3032_time_t t;
        if (rv3032_from_unix(seconds, &t) != RV3032_OK) {
            LOG_W(TAG, "time %lld is outside 2000-2099", (long long)seconds);
            return;
        }
        if (rv3032_set_time(&s_rtc, &t) == RV3032_OK) {
            rv3032_clear_status(&s_rtc, RV3032_ST_PORF | RV3032_ST_VLF); /* valid again */
            set_mark(seconds * 1000, time_us_64()); /* writing the seconds restarts them */
            return;
        }
        LOG_E(TAG, "setting the time failed");
    }
    set_mark(seconds * 1000, time_us_64());
}

void hal_rtc_set_alarm(int64_t seconds)
{
    if (!s_present) {
        return; /* the OS wakes itself by timeout */
    }
    rv3032_time_t t;
    int e;
    if (seconds < 0) {
        e = rv3032_alarm_off(&s_rtc);
    } else if (rv3032_from_unix(seconds, &t) == RV3032_OK) {
        e = rv3032_set_alarm(&s_rtc, t.day, t.hour, t.minute, true);
    } else {
        e = rv3032_alarm_off(&s_rtc);
    }
    if (e) {
        LOG_W(TAG, "alarm not set (%d)", e);
    }
}
