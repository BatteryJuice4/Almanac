#include "os/envsense.h"

#include <string.h>

#include "bme280.h"
#include "hal.h"
#include "os/exp.h"
#include "scd4x.h"
#include "sht4x.h"

#define TAG "env"

static int bus_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)ctx;
    return exp_i2c(addr, tx, (int)ntx, rx, (int)nrx);
}

static void bus_delay_us(void *ctx, unsigned us)
{
    (void)ctx;
    hal_delay_us(us);
}

static const sht4x_bus_t s_sht_bus = {NULL, bus_xfer, bus_delay_us};
static const bme280_bus_t s_bme_bus = {NULL, bus_xfer, bus_delay_us};
static const scd4x_bus_t s_scd_bus = {NULL, bus_xfer, bus_delay_us};
static sht4x_t s_sht = {&s_sht_bus, SHT4X_ADDR_A};
static bme280_t s_bme = {.bus = &s_bme_bus, .addr = BME280_ADDR_LOW};
static scd4x_t s_scd = {&s_scd_bus};

static bool s_has_sht, s_has_bme, s_has_scd;
static uint64_t s_scd_ready_at; /* ms: the stop before starting must have finished */
static bool s_scd_running;

bool env_module_present(void)
{
    const exp_module_t *m = exp_module();
    return m && m->vendor == EXP_VENDOR_PICO_PDA && m->product == EXP_PRODUCT_ENV;
}

static void scd_start(void)
{
    if (s_scd_running) {
        return;
    }
    if (hal_time_ms() < s_scd_ready_at) {
        return; /* still stopping: env_read() tries again */
    }
    if (scd4x_command(&s_scd, SCD4X_CMD_START_PERIODIC) == SCD4X_OK) {
        s_scd_running = true;
    }
}

unsigned env_open(void)
{
    s_has_sht = s_has_bme = s_has_scd = false;
    s_scd_running = false;
    if (!env_module_present()) {
        return 0;
    }
    uint32_t serial;
    s_has_sht = sht4x_serial(&s_sht, &serial) == SHT4X_OK;
    s_has_bme = bme280_init(&s_bme) == BME280_OK;
    /* The SCD41 is normally asleep (powered down last time): wake it. It answers its serial
     * number only when idle; if it doesn't, it may still be measuring (the PDA was reset
     * while it ran): stop it, and start once the stop is done (env_read). */
    uint64_t scd_serial;
    scd4x_wake_up(&s_scd);
    hal_delay_us(SCD4X_WAKE_MS * 1000u);
    s_scd_ready_at = 0;
    if (scd4x_serial(&s_scd, &scd_serial) == SCD4X_OK) {
        s_has_scd = true;
        scd_start();
    } else {
        s_has_scd = scd4x_command(&s_scd, SCD4X_CMD_STOP_PERIODIC) == SCD4X_OK;
        s_scd_ready_at = hal_time_ms() + SCD4X_STOP_MS;
    }
    LOG_I(TAG, "SHT4x %s, BME280 %s, SCD4x %s", s_has_sht ? "yes" : "no", s_has_bme ? "yes" : "no",
          s_has_scd ? "yes" : "no");
    unsigned has = 0;
    if (s_has_sht || s_has_bme) {
        has |= ENV_HAS_TEMP | ENV_HAS_HUMIDITY;
    }
    if (s_has_bme) {
        has |= ENV_HAS_PRESSURE;
    }
    if (s_has_scd) {
        has |= ENV_HAS_CO2;
    }
    return has;
}

unsigned env_open_basic(void)
{
    s_has_sht = s_has_bme = s_has_scd = false;
    s_scd_running = false;
    if (!env_module_present()) {
        return 0;
    }
    uint32_t serial;
    s_has_sht = sht4x_serial(&s_sht, &serial) == SHT4X_OK;
    s_has_bme = bme280_init(&s_bme) == BME280_OK;
    return (s_has_sht || s_has_bme ? ENV_HAS_TEMP | ENV_HAS_HUMIDITY : 0u) |
           (s_has_bme ? ENV_HAS_PRESSURE : 0u);
}

void env_close(void)
{
    if (s_has_scd && env_module_present()) {
        if (s_scd_running) {
            scd4x_command(&s_scd, SCD4X_CMD_STOP_PERIODIC);
            hal_delay_us(SCD4X_STOP_MS * 1000u); /* once, when the app closes */
        }
        scd4x_command(&s_scd, SCD4X_CMD_POWER_DOWN);
    }
    s_scd_running = false;
    s_has_sht = s_has_bme = s_has_scd = false;
}

bool env_read(env_reading_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!env_module_present()) {
        return false;
    }
    /* Both measure at once: start both, one wait, fetch both. */
    bool sht = s_has_sht && sht4x_start(&s_sht, SHT4X_HIGH) == SHT4X_OK;
    bool bme = s_has_bme && bme280_start(&s_bme) == BME280_OK;
    if (sht || bme) {
        hal_delay_us(BME280_WAIT_US > SHT4X_WAIT_HIGH_US ? BME280_WAIT_US : SHT4X_WAIT_HIGH_US);
    }
    int32_t t, rh;
    if (sht && sht4x_fetch(&s_sht, &t, &rh) == SHT4X_OK) {
        out->temp_mc = t;
        out->rh_mpct = rh;
        out->has |= ENV_HAS_TEMP | ENV_HAS_HUMIDITY;
    }
    bme280_reading_t b;
    if (bme && bme280_fetch(&s_bme, &b) == BME280_OK) {
        out->press_pa = (int32_t)b.pressure_pa;
        out->has |= ENV_HAS_PRESSURE;
        if (!(out->has & ENV_HAS_TEMP)) {
            out->temp_mc = b.temp_cdeg_c * 10;
            out->rh_mpct = b.rh_mpct;
            out->has |= ENV_HAS_TEMP | ENV_HAS_HUMIDITY;
        }
    }
    if (s_has_scd) {
        scd_start();
        bool ready = false;
        scd4x_reading_t c;
        if (s_scd_running && scd4x_data_ready(&s_scd, &ready) == SCD4X_OK && ready &&
            scd4x_read(&s_scd, &c) == SCD4X_OK) {
            out->co2_ppm = c.co2_ppm;
            out->has |= ENV_HAS_CO2;
        }
        if (s_scd_running && (out->has & ENV_HAS_PRESSURE)) {
            scd4x_set_ambient_pressure(&s_scd, (uint32_t)out->press_pa); /* better CO2 */
        }
    }
    return out->has != 0;
}
