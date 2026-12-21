/*
 * power_bq25185.c — where power comes from and the battery's voltage (hal_power_source,
 * hal_battery_mv), with a TI BQ25185 charger whose status lines are on a TCA8418's spare
 * pins. Any chip.
 *
 * pins.h:
 *   TCA_CHG_STAT1     tca                   the TCA8418's pin with STAT1
 *   TCA_CHG_STAT2     tca                   STAT2
 *   TCA_QI_STAT       tca                   the wireless charging receiver's status
 *   TCA_VBUS_DET      tca                   USB power, through a divider
 *   PIN_BATT_ADC      adc                   half the battery's voltage
 *   PIN_SENSE_EN      out                   powers the divider and the wheel, high = on
 *   PIN_BATT_ADC_TWIN in?                   a pin joined to PIN_BATT_ADC on the board, kept
 *                                           floating (Rev 0: GP28, joined to GP42 by 1 kΩ)
 *
 * Charger: the BQ25185's STAT1/2, the Qi receiver's status and USB VBUS are TCA8418
 * inputs. drivers/keys_tca8418.c calls inputs_changed() when one changes; the power
 * task reads them and decodes them (drivers/bq25185.h). With no battery fitted STAT2
 * toggles (SLUSF65B 6.3.10): after STAT2_TOGGLES changes within STAT2_WINDOW_MS the
 * task stops listening to it and reports the input alone, until USB or the pad changes.
 *
 * Battery: a 1 MΩ / 1 MΩ divider on PIN_BATT_ADC, powered through PIN_SENSE_EN only while
 * it is read (§3 rule 4), about once a minute while awake and a few seconds after the
 * power source changes. Schematic notes (drawn so on Rev 0, hardware/rev0 block 2):
 *   - PIN_SENSE_EN must switch the HIGH side (battery to the top resistor). A low-side
 *     switch leaves the ADC pin at battery voltage when off, above the RP2350's 3.3 V.
 *   - A 100 nF capacitor from the ADC pin to ground feeds the ADC's sampling from a
 *     500 kΩ source; it charges with τ = 0.5 MΩ × 100 nF = 50 ms, hence SENSE_SETTLE_MS.
 *   - The ADC's reference is the 3V3 rail: its accuracy (about ±1 %) is the
 *     reading's, ±40 mV at 4 V. Calibrate against a meter if that is not enough.
 * Without the TCA8418 this part is not started (devices/<name>/device.cmake:
 * PDA_PART_NEEDS), and the voltage stays unknown (-1); a reading outside
 * BATT_MIN_MV..BATT_MAX_MV is taken as unknown too, logged once.
 *
 * Every wait blocks the task (§3 rule 6); nothing runs while the device is off (Phase 2
 * stops the task's timer with the rest).
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/bq25185.h"
#include "drivers/drv.h"
#include "drivers/keys_tca8418.h"
#include "drivers/sense.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"

#define TAG "power"

#define POWER_STACK 1536 /* bytes */

#define BATT_DIV_NUM    2    /* 1 MΩ / 1 MΩ: the pin sees half the battery */
#define BATT_DIV_DEN    1
#define BATT_MIN_MV     2500
#define BATT_MAX_MV     4500
#define SENSE_SETTLE_MS 250 /* 5 τ of the 100 nF pin capacitor, see above */

#define BATT_EVERY_MS   60000 /* awake: one reading a minute */
#define BATT_AFTER_MS   3000  /* after plugging in or out: let the voltage settle */
#define BATT_REPORT_MV  10    /* smaller changes are not news */
#define INPUT_SETTLE_MS 20    /* status lines have no debounce */
#define STAT2_TOGGLES   4
#define STAT2_WINDOW_MS 4000

static port_sem_t s_changed;
static volatile unsigned s_flags;
static volatile int s_mv = -1;
static bool s_no_battery; /* STAT2 keeps toggling: the BAT pin is only a capacitor */

static void post(void)
{
    evt_post_ctl(EVT_POWER, 0, (int16_t)s_flags);
}

static void tell_battery(int mv);

static void read_battery(void)
{
    static bool warned;
    int pin_mv = sense_mv(PIN_BATT_ADC, SENSE_SETTLE_MS);
    int mv = pin_mv < 0 ? -1 : pin_mv * BATT_DIV_NUM / BATT_DIV_DEN;
    if (mv >= 0 && (mv < BATT_MIN_MV || mv > BATT_MAX_MV)) {
        if (!warned) {
            LOG_W(TAG, "battery reads %d mV: no divider fitted?", mv);
            warned = true;
        }
        mv = -1;
    }
    if (s_no_battery) {
        mv = -1; /* the divider reads the charger's capacitor, not a cell */
    }
    int was = s_mv;
    if ((mv < 0) != (was < 0) ||
        (mv >= 0 && (mv - was > BATT_REPORT_MV || was - mv > BATT_REPORT_MV))) {
        s_mv = mv;
        tell_battery(mv);
        post();
    }
}

/* Reads the status lines; returns true if USB or the pad came or went. */
static bool read_inputs(void)
{
    static bool have;
    static unsigned ext_was;
    static bool stat2_was;
    static uint32_t toggles[STAT2_TOGGLES]; /* ms */
    static int ntog;

    uint32_t lv;
    if (!keys_tca8418_inputs(&lv)) {
        return false;
    }
    bool s1 = lv >> TCA_CHG_STAT1 & 1, s2 = lv >> TCA_CHG_STAT2 & 1;
    bool usb = lv >> TCA_VBUS_DET & 1, pad = lv >> TCA_QI_STAT & 1;
    unsigned ext = (usb ? HAL_PWR_USB : 0u) | (pad ? HAL_PWR_WIRELESS : 0u);
    bool source_changed = have && ext != ext_was;

    if (source_changed && s_no_battery) {
        s_no_battery = false; /* look again */
        keys_tca8418_status_events(TCA_CHG_STAT2, true);
    }
    if (have && s2 != stat2_was && ext) {
        uint32_t now = (uint32_t)hal_time_ms();
        toggles[ntog++ % STAT2_TOGGLES] = now;
        if (ntog >= STAT2_TOGGLES &&
            now - toggles[ntog % STAT2_TOGGLES] < STAT2_WINDOW_MS) {
            LOG_W(TAG, "charger status keeps toggling: no battery?");
            s_no_battery = true;
            keys_tca8418_status_events(TCA_CHG_STAT2, false);
        }
    }
    if (source_changed) {
        ntog = 0;
    }
    have = true;
    ext_was = ext;
    stat2_was = s2;

    unsigned f = s_no_battery ? ext : bq25185_flags(s1, s2, usb, pad);
    if (f != s_flags) {
        LOG_I(TAG, "source: %s%s%s%s%s", f & HAL_PWR_USB ? "USB " : "",
              f & HAL_PWR_WIRELESS ? "pad " : "", f & HAL_PWR_CHARGING ? "charging" : "",
              f & HAL_PWR_FULL ? "full" : "", f & HAL_PWR_FAULT ? "FAULT" : "");
        s_flags = f;
        if (s_no_battery) {
            s_mv = -1; /* the BAT pin is only a capacitor */
        }
        post();
    }
    return source_changed;
}

static void power_task(void *arg)
{
    (void)arg;
    read_inputs();
    uint64_t next = hal_time_ms(); /* a first reading now */
    for (;;) {
        uint64_t now = hal_time_ms();
        if (port_sem_take(s_changed, next > now ? (int)(next - now) : 0)) {
            port_sleep_ms(INPUT_SETTLE_MS);
            port_sem_take(s_changed, 0); /* the same change, reported twice */
            if (read_inputs()) {
                next = hal_time_ms() + BATT_AFTER_MS;
            }
            continue;
        }
        read_battery();
        next = hal_time_ms() + BATT_EVERY_MS;
    }
}

static void inputs_changed(void)
{
    port_sem_give(s_changed);
}

static drv_state_t start(void);
const drv_t drv_power_bq25185 = {"battery and charger", start};

static void tell_battery(int mv)
{
    drv_set_state(&drv_power_bq25185, mv < 0 ? DRV_MISSING : DRV_PRESENT);
    if (mv < 0) {
        drv_note(&drv_power_bq25185, "pin %d: no plausible reading", PIN_BATT_ADC);
    } else {
        drv_note(&drv_power_bq25185, "pin %d: %d mV", PIN_BATT_ADC, mv);
    }
}

static drv_state_t start(void)
{
    sense_start();
#ifdef PIN_BATT_ADC_TWIN
    port_pin(PIN_BATT_ADC_TWIN, PORT_FLOAT); /* no pull to load the divider */
#endif
    s_changed = port_sem_new();
    if (!s_changed || !port_task("power", power_task, NULL, POWER_STACK, PORT_PRIO_NORMAL)) {
        LOG_E(TAG, "no memory for the power task");
        return DRV_MISSING;
    }
    keys_tca8418_on_status(inputs_changed);
    drv_note(&drv_power_bq25185, "pin %d; no reading yet", PIN_BATT_ADC);
    return DRV_UNSEEN;
}

unsigned hal_power_source(void)
{
    return s_flags;
}

int hal_battery_mv(void)
{
    return s_mv;
}
