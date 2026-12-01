/*
 * power_pico.c — where power comes from and the battery's voltage (hal_power_source,
 * hal_battery_mv), and the shared sense ADC (board_sense_mv).
 *
 * Charger: the BQ25185's STAT1/2, the Qi receiver's status and USB VBUS are TCA8418
 * inputs (pins.h TCA_*). board/keypad_pico.c calls power_pico_inputs_changed() when one
 * changes; the power task reads them and decodes them (drivers/bq25185.h). With no
 * battery fitted STAT2 toggles (SLUSF65B 6.3.10): after STAT2_TOGGLES changes within
 * STAT2_WINDOW_MS the task stops listening to it and reports the input alone, until USB or
 * the pad changes.
 *
 * Battery: a 1 MΩ / 1 MΩ divider on PIN_BATT_ADC, powered through PIN_SENSE_EN only while
 * it is read (§3 rule 4), about once a minute while awake and a few seconds after the
 * power source changes. Schematic notes (PROVISIONAL, check at the schematic):
 *   - PIN_SENSE_EN must switch the HIGH side (battery to the top resistor). A low-side
 *     switch leaves the ADC pin at battery voltage when off, above the RP2350's 3.3 V.
 *   - A 100 nF capacitor from the ADC pin to ground feeds the ADC's sampling from a
 *     500 kΩ source; it charges with τ = 0.5 MΩ × 100 nF = 50 ms, hence SENSE_SETTLE_MS.
 *   - The ADC's reference is the 3V3 rail (ADC_VREF_MV): its accuracy (about ±1 %) is the
 *     reading's, ±40 mV at 4 V. Calibrate against a meter if that is not enough.
 * The divider is on the Rev 0 carrier with the TCA8418, so without that chip (the bare
 * Pico Plus 2 W, whose GP40 floats) nothing is read and the voltage stays unknown (-1);
 * a reading outside BATT_MIN_MV..BATT_MAX_MV is taken as unknown too, logged once.
 *
 * Every wait blocks the task (§3 rule 6); nothing runs while the device is off (Phase 2
 * stops the task's timer with the rest).
 *
 * UNTESTED ON HARDWARE.
 */
#include "FreeRTOS.h"
#include "board.h"
#include "drivers/bq25185.h"
#include "hal.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "os/evt.h"
#include "pins.h"
#include "semphr.h"
#include "task.h"

#define TAG "power"

#define POWER_STACK 384 /* words */
#define POWER_PRIO  (tskIDLE_PRIORITY + 2)

#define ADC_VREF_MV     3300 /* PROVISIONAL: the module's ADC_AVDD (3V3 rail) */
#define BATT_DIV_NUM    2    /* 1 MΩ / 1 MΩ: the pin sees half the battery */
#define BATT_DIV_DEN    1
#define BATT_MIN_MV     2500
#define BATT_MAX_MV     4500
#define SENSE_SETTLE_MS 250 /* 5 τ of the 100 nF pin capacitor, see above */
#define SENSE_SAMPLES   16

#define BATT_EVERY_MS   60000 /* awake: one reading a minute */
#define BATT_AFTER_MS   3000  /* after plugging in or out: let the voltage settle */
#define BATT_REPORT_MV  10    /* smaller changes are not news */
#define INPUT_SETTLE_MS 20    /* status lines have no debounce */
#define STAT2_TOGGLES   4
#define STAT2_WINDOW_MS 4000

static SemaphoreHandle_t s_adc_lock;
static TaskHandle_t s_task;
static volatile unsigned s_flags;
static volatile int s_mv = -1;
static bool s_no_battery; /* STAT2 keeps toggling: the BAT pin is only a capacitor */

int board_sense_mv(int pin, int settle_ms)
{
    if (pin < (int)ADC_BASE_PIN || pin >= (int)(ADC_BASE_PIN + NUM_ADC_CHANNELS - 1) ||
        !s_adc_lock) {
        return -1;
    }
    xSemaphoreTake(s_adc_lock, portMAX_DELAY);
    gpio_put(PIN_SENSE_EN, 1);
    vTaskDelay(pdMS_TO_TICKS(settle_ms));
    adc_select_input((uint)(pin - ADC_BASE_PIN));
    uint32_t sum = 0;
    for (int i = 0; i < SENSE_SAMPLES; i++) {
        sum += adc_read(); /* 2 µs each */
    }
    gpio_put(PIN_SENSE_EN, 0);
    xSemaphoreGive(s_adc_lock);
    return (int)((sum * ADC_VREF_MV + (SENSE_SAMPLES * 4096u) / 2) / (SENSE_SAMPLES * 4096u));
}

static void post(void)
{
    evt_post_ctl(EVT_POWER, 0, (int16_t)s_flags);
}

static void read_battery(void)
{
    static bool warned;
    int pin_mv = board_sense_mv(PIN_BATT_ADC, SENSE_SETTLE_MS);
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
        board_probe_battery(mv);
        post();
    }
}

/* Reads the status lines; returns true if USB or the pad came or went. */
static bool read_inputs(void)
{
    static bool have;
    static unsigned ext_was;
    static bool stat2_was;
    static TickType_t toggles[STAT2_TOGGLES];
    static int ntog;

    uint32_t lv;
    if (!board_tca_inputs(&lv)) {
        return false;
    }
    bool s1 = lv >> TCA_CHG_STAT1 & 1, s2 = lv >> TCA_CHG_STAT2 & 1;
    bool usb = lv >> TCA_VBUS_DET & 1, pad = lv >> TCA_QI_STAT & 1;
    unsigned ext = (usb ? HAL_PWR_USB : 0u) | (pad ? HAL_PWR_WIRELESS : 0u);
    bool source_changed = have && ext != ext_was;

    if (source_changed && s_no_battery) {
        s_no_battery = false; /* look again */
        board_tca_status_events(TCA_CHG_STAT2, true);
    }
    if (have && s2 != stat2_was && ext) {
        TickType_t now = xTaskGetTickCount();
        toggles[ntog++ % STAT2_TOGGLES] = now;
        if (ntog >= STAT2_TOGGLES &&
            now - toggles[ntog % STAT2_TOGGLES] < pdMS_TO_TICKS(STAT2_WINDOW_MS)) {
            LOG_W(TAG, "charger status keeps toggling: no battery?");
            s_no_battery = true;
            board_tca_status_events(TCA_CHG_STAT2, false);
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
    TickType_t next = xTaskGetTickCount(); /* a first reading now */
    for (;;) {
        TickType_t now = xTaskGetTickCount();
        TickType_t wait = (TickType_t)(next - now) > pdMS_TO_TICKS(BATT_EVERY_MS) ? 0 : next - now;
        if (ulTaskNotifyTake(pdTRUE, wait)) {
            vTaskDelay(pdMS_TO_TICKS(INPUT_SETTLE_MS));
            ulTaskNotifyTake(pdTRUE, 0); /* the same change, reported twice */
            if (read_inputs()) {
                next = xTaskGetTickCount() + pdMS_TO_TICKS(BATT_AFTER_MS);
            }
            continue;
        }
        read_battery();
        next = xTaskGetTickCount() + pdMS_TO_TICKS(BATT_EVERY_MS);
    }
}

void power_pico_inputs_changed(void)
{
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

bool power_pico_init(bool carrier)
{
    gpio_init(PIN_SENSE_EN);
    gpio_put(PIN_SENSE_EN, 0);
    gpio_set_dir(PIN_SENSE_EN, GPIO_OUT);
    adc_init();
    adc_gpio_init(PIN_BATT_ADC); /* digital input off, no pulls */
    s_adc_lock = xSemaphoreCreateMutex();
    if (!carrier) {
        return false; /* no carrier board: no divider, no status lines */
    }
    if (!s_adc_lock ||
        xTaskCreate(power_task, "power", POWER_STACK, NULL, POWER_PRIO, &s_task) != pdPASS) {
        LOG_E(TAG, "no memory for the power task");
        return false;
    }
    return true;
}

unsigned hal_power_source(void)
{
    return s_flags;
}

int hal_battery_mv(void)
{
    return s_mv;
}
