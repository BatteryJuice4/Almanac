/*
 * clock_rv3032.c — the wall clock and alarm of hal.h on the RV-3032-C7, through our driver
 * (third_party/rv3032-driver, MIT) on the shared I2C bus (port_i2c). Any chip.
 *
 * pins.h:
 *   I2C_ADDR_RV3032   i2c     =0x51         fixed in the chip
 *   PIN_RTC_INT       wake    !TCA_RTC_INT  INT, the alarm, active low
 *   TCA_RTC_INT       tca?                  or INT on a TCA8418 spare pin (list it in
 *                                           TCA_SPARE_PINS as TCA_STATUS_PULLUP): an alarm then
 *                                           wakes through the keypad's INT (Rev 0)
 *
 * UNTESTED ON HARDWARE. Without the chip (the bare Pico Plus 2 W) the clock counts from
 * boot as before, and alarms are left to the OS's own timeouts.
 *
 * Reading: the chip is read at boot, after hal_rtc_set and then once a minute; in between
 * the time is the last reading plus the microsecond timer, so hal_rtc_get costs no I2C.
 * The hundredths register makes a reading good to ~10 ms. A chip that answers but holds
 * no valid time (after losing power) stays in use: the timer counts until hal_rtc_set
 * writes it. A time the chip would not take is written again at the next minute's check,
 * instead of the chip's old time being read back over it.
 *
 * Configuration (stored in the chip's EEPROM on first boot, rewritten only if it differs):
 *   - CLKOUT 1 Hz, **off at power-on**: it is the display's EXTCOMIN (lcd_sharp.c), which
 *     must not run while the panel is unpowered (CLAUDE.md §3 rule 5). As delivered the
 *     chip runs 32.768 kHz from power-on, so a fresh chip does that until its first boot.
 *   - Daily EEPROM refresh off, so CLKOUT stays as lcd_sharp.c sets it.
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
 */
#include "drivers/clock_rv3032.h"

#include "drivers/drv.h"
#include "hal.h"
#include "pins.h"
#include "port.h"
#include "rv3032.h"

#define TAG          "rtc"
#define RESYNC_US    (60ull * 1000000ull)
#define RTC_BACKUP    RV3032_BSM_DSM
#define RTC_TRICKLE   RV3032_TCM_VDD /* from VDD through a Schottky (DSM): ~3.05 V */
#define RTC_TRICKLE_R RV3032_TCR_7K

static int i2c_cb(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                  size_t nrx)
{
    (void)ctx;
    return port_i2c(addr, tx, ntx, rx, nrx);
}

static void delay_cb(void *ctx, unsigned ms)
{
    (void)ctx;
    port_sleep_ms(ms);
}

static const rv3032_bus_t s_bus = {NULL, i2c_cb, delay_cb};
static rv3032_t s_rtc = {&s_bus};
static bool s_present;
static bool s_clkout_ok; /* configured for 1 Hz: CLKOUT may be the display's EXTCOMIN */
static bool s_unsaved;   /* the chip did not take the last hal_rtc_set: write it again */

/* The clock: at port_time_us() == s_mark_us it was s_mark_ms (Unix milliseconds). */
static int64_t s_mark_ms;
static uint64_t s_mark_us;

static void set_mark(int64_t ms, uint64_t us)
{
    uint32_t st = port_critical_enter();
    s_mark_ms = ms;
    s_mark_us = us;
    port_critical_exit(st);
}

/* The clock now, in ms, with the timer read under the same lock as the mark: another
 * task moving the mark meanwhile can never make the difference wrap. `us_out`: when. */
static int64_t now_ms(uint64_t *us_out)
{
    uint32_t st = port_critical_enter();
    uint64_t us = port_time_us();
    int64_t ms = s_mark_ms + (int64_t)(us - s_mark_us) / 1000;
    port_critical_exit(st);
    if (us_out) {
        *us_out = us;
    }
    return ms;
}

/* Writes the time `ms` to the chip. */
static bool write_chip(int64_t ms)
{
    rv3032_time_t t;
    int64_t s = ms >= 0 ? ms / 1000 : (ms - 999) / 1000;
    if (rv3032_from_unix(s, &t) != RV3032_OK || rv3032_set_time(&s_rtc, &t) != RV3032_OK) {
        return false;
    }
    rv3032_clear_status(&s_rtc, RV3032_ST_PORF | RV3032_ST_VLF); /* valid again */
    return true;
}

/* Read the chip and move the mark there (or, if it still lacks the time last set, write
 * that first). */
static bool resync(void)
{
    uint64_t us;
    if (s_unsaved) {
        int64_t ms = now_ms(&us);
        if (!write_chip(ms)) {
            set_mark(ms, us); /* keep counting from the time that was set */
            return false;
        }
        s_unsaved = false;
        set_mark(ms - ms % 1000, port_time_us()); /* writing the seconds restarts them */
        return true;
    }
    rv3032_time_t t;
    us = port_time_us();
    int e = rv3032_get_time(&s_rtc, &t);
    static bool s_failing; /* log once, not every minute while the chip has no time */
    if (e) {
        if (!s_failing) {
            LOG_W(TAG, "read failed (%d); keeping the timer's count", e);
        }
        s_failing = true;
        uint64_t now;
        int64_t ms = now_ms(&now);
        set_mark(ms, now); /* retry in a minute */
        return false;
    }
    s_failing = false;
    set_mark(rv3032_to_unix(&t) * 1000 + t.hundredths * 10, us);
    return true;
}

/* The 1 Hz output must not feed a display that is off; the display's own part turns it back
 * on with the picture. */
static bool before_off(bool off)
{
    if (off) {
        clock_rv3032_clkout(false);
    }
    return true;
}

static drv_state_t start(void);
const drv_t drv_clock_rv3032 = {"clock (RV-3032-C7)", start};

static drv_state_t start(void)
{
    s_present = drv_i2c_there(I2C_ADDR_RV3032) && rv3032_probe(&s_rtc) != RV3032_E_BUS;
    if (!s_present) {
        drv_note(&drv_clock_rv3032, "I2C 0x%02x; time counts from the start", I2C_ADDR_RV3032);
        return DRV_MISSING;
    }
#ifdef PIN_RTC_INT
    drv_note(&drv_clock_rv3032, "I2C 0x%02x, INT pin %d", I2C_ADDR_RV3032, PIN_RTC_INT);
    port_pin(PIN_RTC_INT, PORT_PULLUP); /* open drain; a board pull-up can replace this */
    drv_wake_line(PIN_RTC_INT, false, true, NULL);
#else
    /* INT is a TCA8418 input (keys_tca8418.c sets it up from TCA_SPARE_PINS): the alarm wakes
     * the device through the keypad's line, and the chip's own timer wakes it on time too
     * (port/common/power_off.c), so there is no wake line of the clock's here. */
    drv_note(&drv_clock_rv3032, "I2C 0x%02x, INT on the TCA8418's pin %d", I2C_ADDR_RV3032, TCA_RTC_INT);
#endif
    drv_before_off(before_off);
    rv3032_config_t c = rv3032_config_default;
    c.backup = RTC_BACKUP;
    c.trickle = RTC_TRICKLE;
    c.trickle_r = RTC_TRICKLE_R;
    c.clkout_freq = RV3032_CLKOUT_1HZ;
    c.clkout_at_por = false;
    c.auto_refresh = false;
    int e = rv3032_configure(&s_rtc, &c, true);
    s_clkout_ok = e == RV3032_OK;
    if (e) {
        /* CLKOUT may still be the factory 32.768 kHz: never the display's EXTCOMIN, and
         * off so it does not feed the panel's pin. */
        LOG_E(TAG, "configuration failed (%d): CLKOUT off, no COM inversion", e);
        rv3032_clkout(&s_rtc, false);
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
        /* It answers but has no valid time: still the clock (hal_rtc_set repairs it). */
        LOG_W(TAG, "no valid time on the chip; counting from boot until it is set");
        return DRV_PRESENT;
    }
    int16_t temp = 0;
    rv3032_temperature(&s_rtc, &temp);
    LOG_I(TAG, "RV-3032-C7 at %lld, %d C", (long long)(s_mark_ms / 1000), temp / 16);
    return DRV_PRESENT;
}

bool clock_rv3032_clkout(bool on)
{
    if (on && !s_clkout_ok) {
        return false; /* not set to 1 Hz (start) */
    }
    return s_present && rv3032_clkout(&s_rtc, on) == RV3032_OK;
}

int64_t hal_rtc_get(void)
{
    uint64_t us;
    int64_t ms = now_ms(&us);
    uint32_t st = port_critical_enter();
    bool due = (int64_t)(us - s_mark_us) >= (int64_t)RESYNC_US;
    port_critical_exit(st);
    if (s_present && due) {
        resync();
        ms = now_ms(NULL);
    }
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
        if (write_chip(seconds * 1000) || write_chip(seconds * 1000)) { /* one retry */
            s_unsaved = false;
            set_mark(seconds * 1000, port_time_us()); /* writing the seconds restarts them */
            return;
        }
        /* Kept here and written at the next check, never undone by the chip's old time. */
        LOG_E(TAG, "setting the time failed; trying again within a minute");
        s_unsaved = true;
    }
    set_mark(seconds * 1000, port_time_us());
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
