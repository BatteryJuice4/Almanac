/*
 * env_fake.c — a simulated Environment Sensor module (os/envsense.h): the three chips on
 * its I2C, answering as their datasheets say, so the real drivers run against them.
 *
 *   SHT4x at 0x44   one-byte commands, 6-byte answers with CRCs (serial, measure)
 *   BME280 at 0x76  registers: id, reset, trimming, ctrl/status, forced-mode data
 *   SCD41 at 0x62   16-bit commands; periodic mode with a result each 5 s of simulated
 *                   time; data-ready; power down / wake up
 *
 * Scripts set the readings with `env temp|humidity|pressure|co2 VALUE` and plug the module
 * in with `exp insert env` (or `env-basic`: no CO2 sensor).
 */
#include "env_fake.h"

#include <string.h>

#include "bme280.h"
#include "hal.h"

static bool s_on, s_with_co2;
static double s_temp = 21.5, s_rh = 45.0, s_hpa = 1013.2;
static int s_co2 = 650;

/* ---- SHT4x ---- */
static uint8_t s_sht_cmd;

/* ---- BME280: Bosch's published example trimming for T and P, plausible H values ---- */
static const bme280_calib_t CAL = {
    .t1 = 27504, .t2 = 26435, .t3 = -1000,
    .p1 = 36477, .p2 = -10685, .p3 = 3024, .p4 = 2855, .p5 = 140, .p6 = -7, .p7 = 15500,
    .p8 = -14600, .p9 = 6000,
    .h1 = 75, .h2 = 362, .h3 = 0, .h4 = 313, .h5 = 50, .h6 = 30,
};
static uint8_t s_bme[256];

/* ---- SCD41 ---- */
static uint16_t s_scd_cmd;
static bool s_scd_periodic, s_scd_asleep, s_scd_unread;
static uint64_t s_scd_next_ms;

void sim_env_plugged(bool on, bool with_co2)
{
    s_on = on;
    s_with_co2 = with_co2;
    s_scd_periodic = s_scd_asleep = s_scd_unread = false;
    memset(s_bme, 0, sizeof(s_bme));
}

void sim_env_set(const char *what, double v)
{
    if (!strcmp(what, "temp")) {
        s_temp = v;
    } else if (!strcmp(what, "humidity")) {
        s_rh = v;
    } else if (!strcmp(what, "pressure")) {
        s_hpa = v;
    } else if (!strcmp(what, "co2")) {
        s_co2 = (int)v;
    }
}

static uint8_t crc8(const uint8_t *d, int n)
{
    uint8_t c = 0xFF;
    for (int i = 0; i < n; i++) {
        c ^= d[i];
        for (int b = 0; b < 8; b++) {
            c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x31) : (uint8_t)(c << 1);
        }
    }
    return c;
}

static void put_word(uint8_t *p, uint16_t w)
{
    p[0] = (uint8_t)(w >> 8);
    p[1] = (uint8_t)w;
    p[2] = crc8(p, 2);
}

static uint16_t raw16(double v)
{
    double r = v * 65535.0 + 0.5;
    return (uint16_t)(r < 0 ? 0 : r > 65535 ? 65535 : r);
}

/* ---- SHT4x ---- */

static int sht(const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (ntx == 1) {
        s_sht_cmd = tx[0];
        return 0;
    }
    if (nrx != 6) {
        return -1;
    }
    if (s_sht_cmd == 0x89) {
        put_word(rx, 0x0A1B);
        put_word(rx + 3, 0x2C3D);
    } else if (s_sht_cmd == 0xFD || s_sht_cmd == 0xF6 || s_sht_cmd == 0xE0) {
        put_word(rx, raw16((s_temp + 45.0) / 175.0));
        put_word(rx + 3, raw16((s_rh + 6.0) / 125.0));
    } else {
        return -1;
    }
    return 0;
}

/* ---- BME280 ---- */

/* The raw ADC value whose compensated output is closest to `want` (binary search: each
 * output is monotonic in its input). which: 0 temperature (centi-°C), 1 pressure (Pa),
 * 2 humidity (milli-%). */
static int32_t bme_raw(int which, double want, int32_t adc_t)
{
    int32_t lo = 0, hi = which == 2 ? 65535 : 1048575;
    bool rising = which != 1; /* pressure falls as its ADC value rises */
    while (lo < hi) {
        int32_t mid = lo + (hi - lo) / 2;
        bme280_reading_t r;
        bme280_compensate(&CAL, which == 0 ? mid : adc_t, which == 1 ? mid : 415148,
                          which == 2 ? mid : 30000, &r);
        double got = which == 0 ? r.temp_cdeg_c : which == 1 ? (double)r.pressure_pa : r.rh_mpct;
        if ((got < want) == rising) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static void bme_measure(void)
{
    int32_t t = bme_raw(0, s_temp * 100.0, 0);
    int32_t p = bme_raw(1, s_hpa * 100.0, t);
    int32_t h = bme_raw(2, s_rh * 1000.0, t);
    s_bme[0xF7] = (uint8_t)(p >> 12);
    s_bme[0xF8] = (uint8_t)(p >> 4);
    s_bme[0xF9] = (uint8_t)(p << 4);
    s_bme[0xFA] = (uint8_t)(t >> 12);
    s_bme[0xFB] = (uint8_t)(t >> 4);
    s_bme[0xFC] = (uint8_t)(t << 4);
    s_bme[0xFD] = (uint8_t)(h >> 8);
    s_bme[0xFE] = (uint8_t)h;
}

static void bme_trimming(void)
{
    uint16_t w[12] = {CAL.t1, (uint16_t)CAL.t2, (uint16_t)CAL.t3, CAL.p1, (uint16_t)CAL.p2,
                      (uint16_t)CAL.p3, (uint16_t)CAL.p4, (uint16_t)CAL.p5, (uint16_t)CAL.p6,
                      (uint16_t)CAL.p7, (uint16_t)CAL.p8, (uint16_t)CAL.p9};
    for (int i = 0; i < 12; i++) {
        s_bme[0x88 + 2 * i] = (uint8_t)w[i];
        s_bme[0x89 + 2 * i] = (uint8_t)(w[i] >> 8);
    }
    s_bme[0xA1] = CAL.h1;
    s_bme[0xE1] = (uint8_t)CAL.h2;
    s_bme[0xE2] = (uint8_t)(CAL.h2 >> 8);
    s_bme[0xE3] = CAL.h3;
    s_bme[0xE4] = (uint8_t)(CAL.h4 >> 4);
    s_bme[0xE5] = (uint8_t)((CAL.h4 & 0x0F) | (CAL.h5 & 0x0F) << 4);
    s_bme[0xE6] = (uint8_t)(CAL.h5 >> 4);
    s_bme[0xE7] = (uint8_t)CAL.h6;
}

static int bme(const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (ntx < 1) {
        return -1;
    }
    bme_trimming(); /* in the chip's NVM: always there */
    s_bme[0xD0] = 0x60;
    if (ntx == 2) {
        if (tx[0] == 0xF4 && (tx[1] & 3) == 1) {
            bme_measure(); /* the simulated chip finishes at once, back to sleep */
            s_bme[0xF4] = (uint8_t)(tx[1] & ~3);
        } else if (tx[0] != 0xE0) {
            s_bme[tx[0]] = tx[1];
        }
        return 0;
    }
    for (int i = 0; i < nrx; i++) {
        rx[i] = s_bme[(uint8_t)(tx[0] + i)];
    }
    return 0;
}

/* ---- SCD41 ---- */

static void scd_tick(void)
{
    if (s_scd_periodic && hal_time_ms() >= s_scd_next_ms) {
        s_scd_unread = true;
        s_scd_next_ms = hal_time_ms() + 5000;
    }
}

static int scd(const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    scd_tick();
    if (ntx >= 2) {
        uint16_t cmd = (uint16_t)(tx[0] << 8 | tx[1]);
        if (s_scd_asleep) {
            if (cmd == 0x36F6) {
                s_scd_asleep = false;
            }
            return -1; /* asleep; wake_up is never acknowledged */
        }
        s_scd_cmd = cmd;
        switch (cmd) {
        case 0x21B1: /* start periodic */
            s_scd_periodic = true;
            s_scd_next_ms = hal_time_ms() + 5000;
            break;
        case 0x3F86: /* stop periodic */
            s_scd_periodic = false;
            break;
        case 0x36E0: /* power down */
            if (s_scd_periodic) {
                return -1;
            }
            s_scd_asleep = true;
            break;
        case 0x3682: /* serial: idle only */
            if (s_scd_periodic) {
                return -1;
            }
            break;
        default:
            break;
        }
        return 0;
    }
    if (s_scd_cmd == 0xE4B8 && nrx == 3) {
        put_word(rx, s_scd_unread ? 0x8006 : 0x8000);
    } else if (s_scd_cmd == 0xEC05 && nrx == 9) {
        if (!s_scd_unread) {
            return -1;
        }
        s_scd_unread = false;
        put_word(rx, (uint16_t)s_co2);
        put_word(rx + 3, raw16((s_temp + 45.0) / 175.0));
        put_word(rx + 6, raw16(s_rh / 100.0));
    } else if (s_scd_cmd == 0x3682 && nrx == 9) {
        put_word(rx, 0x1111);
        put_word(rx + 3, 0x2222);
        put_word(rx + 6, 0x3333);
    } else {
        return -1;
    }
    return 0;
}

int sim_env_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!s_on) {
        return -1;
    }
    switch (addr) {
    case SIM_ENV_SHT4X:
        return sht(tx, ntx, rx, nrx);
    case SIM_ENV_BME280:
        return bme(tx, ntx, rx, nrx);
    case SIM_ENV_SCD4X:
        return s_with_co2 ? scd(tx, ntx, rx, nrx) : -1;
    default:
        return -1;
    }
}
