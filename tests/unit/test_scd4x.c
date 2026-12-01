/*
 * test_scd4x.c — the SCD4x driver (src/scd4x.c) against a fake sensor.
 * https://github.com/BatteryJuice4/scd4x-driver — MIT licence.
 *
 * The fake follows the datasheet (Version 1.7): 16-bit commands, word + CRC-8 data, a
 * 1 ms command time before an answer can be read, a NACK when no measurement is waiting,
 * idle-only commands refused while measuring, and the datasheet's own examples
 * (Table 11: 500 ppm / 25 °C / 37 %RH; Table 25: data-ready word 0x8000 = not ready;
 * Table 17: 98 700 Pa written as 0x03DB with CRC 0x42).
 */
#include <string.h>

#include "scd4x.h"
#include "test.h"

static uint64_t g_now_us, g_answer_at_us;
static uint16_t g_cmd;
static uint16_t g_arg;
static bool g_present = true, g_periodic, g_asleep, g_data, g_answer_ok;
static int g_bad_crc_word = -1;
static uint16_t g_words[3] = {0x01F4, 0x6667, 0x5EB9}; /* the datasheet's example */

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

static int xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)ctx;
    if (!g_present || addr != SCD4X_ADDR) {
        return -1;
    }
    if (ntx) {
        CHECK_EQ(nrx, 0);
        CHECK(ntx == 2 || ntx == 5);
        g_cmd = (uint16_t)(tx[0] << 8 | tx[1]);
        if (g_asleep) {
            if (g_cmd == SCD4X_CMD_WAKE_UP) {
                g_asleep = false;
            }
            return -1; /* asleep, and wake_up itself is never acknowledged */
        }
        if (ntx == 5) {
            CHECK_EQ(crc8(tx + 2, 2), tx[4]);
            g_arg = (uint16_t)(tx[2] << 8 | tx[3]);
        }
        bool idle_only = g_cmd == SCD4X_CMD_SERIAL || g_cmd == SCD4X_CMD_SINGLE_SHOT ||
                         g_cmd == SCD4X_CMD_POWER_DOWN;
        if (g_periodic && idle_only) {
            return -1;
        }
        g_answer_ok = g_cmd == SCD4X_CMD_SERIAL || g_cmd == SCD4X_CMD_DATA_READY ||
                      (g_cmd == SCD4X_CMD_READ_MEASUREMENT && g_data);
        g_answer_at_us = g_now_us + 1000;
        if (g_cmd == SCD4X_CMD_START_PERIODIC) {
            g_periodic = true;
        } else if (g_cmd == SCD4X_CMD_STOP_PERIODIC) {
            g_periodic = false;
        } else if (g_cmd == SCD4X_CMD_POWER_DOWN) {
            g_asleep = true;
        }
        return 0;
    }
    if (!g_answer_ok || g_now_us < g_answer_at_us) {
        return -1;
    }
    uint16_t w[3];
    int n = 3;
    if (g_cmd == SCD4X_CMD_SERIAL) {
        w[0] = 0xF896;
        w[1] = 0x9F07;
        w[2] = 0x3BB3;
    } else if (g_cmd == SCD4X_CMD_DATA_READY) {
        w[0] = g_data ? 0x8006 : 0x8000; /* the top bits mean nothing */
        n = 1;
    } else {
        memcpy(w, g_words, sizeof(w));
        g_data = false; /* the buffer empties on read-out */
    }
    CHECK_EQ(nrx, (size_t)(3 * n));
    for (int i = 0; i < n; i++) {
        rx[3 * i] = (uint8_t)(w[i] >> 8);
        rx[3 * i + 1] = (uint8_t)w[i];
        rx[3 * i + 2] = crc8(rx + 3 * i, 2);
        if (i == g_bad_crc_word) {
            rx[3 * i + 2] ^= 0x40;
        }
    }
    g_answer_ok = false;
    return 0;
}

static void delay_us(void *ctx, unsigned us)
{
    (void)ctx;
    g_now_us += us;
}

static const scd4x_bus_t bus = {NULL, xfer, delay_us};

int main(void)
{
    scd4x_t dev = {&bus};
    const uint8_t beef[] = {0xBE, 0xEF};
    CHECK_EQ(scd4x_crc(beef, 2), 0x92);
    const uint8_t p[] = {0x03, 0xDB}; /* Table 17 */
    CHECK_EQ(scd4x_crc(p, 2), 0x42);

    uint64_t serial = 0;
    CHECK_EQ(scd4x_serial(&dev, &serial), SCD4X_OK);
    CHECK_EQ(serial, 0xF8969F073BB3ull);

    /* Periodic: not ready, then the datasheet's example result, read once. */
    CHECK_EQ(scd4x_command(&dev, SCD4X_CMD_START_PERIODIC), SCD4X_OK);
    bool ready = true;
    CHECK_EQ(scd4x_data_ready(&dev, &ready), SCD4X_OK);
    CHECK(!ready);
    scd4x_reading_t r = {0};
    CHECK_EQ(scd4x_read(&dev, &r), SCD4X_E_BUS); /* nothing waiting: NACK */
    g_data = true;
    CHECK_EQ(scd4x_data_ready(&dev, &ready), SCD4X_OK);
    CHECK(ready);
    CHECK_EQ(scd4x_read(&dev, &r), SCD4X_OK);
    CHECK_EQ(r.co2_ppm, 500);
    CHECK(r.t_mdeg_c >= 24990 && r.t_mdeg_c <= 25010);
    CHECK(r.rh_mpct >= 36990 && r.rh_mpct <= 37010);
    CHECK_EQ(scd4x_read(&dev, &r), SCD4X_E_BUS); /* emptied */

    /* Pressure compensation, allowed while measuring; the range is checked. */
    CHECK_EQ(scd4x_set_ambient_pressure(&dev, 98700), SCD4X_OK);
    CHECK_EQ(g_cmd, SCD4X_CMD_AMBIENT_PRESSURE);
    CHECK_EQ(g_arg, 0x03DB);
    CHECK_EQ(scd4x_set_ambient_pressure(&dev, 50000), SCD4X_E_ARG);
    CHECK_EQ(scd4x_set_ambient_pressure(&dev, 130000), SCD4X_E_ARG);

    /* Idle-only commands fail while measuring; stop, then they work. */
    CHECK_EQ(scd4x_serial(&dev, &serial), SCD4X_E_BUS);
    CHECK_EQ(scd4x_command(&dev, SCD4X_CMD_STOP_PERIODIC), SCD4X_OK);
    g_now_us += SCD4X_STOP_MS * 1000ull;
    CHECK_EQ(scd4x_serial(&dev, &serial), SCD4X_OK);

    /* Power down and wake up (the wake-up NACK is not an error). */
    CHECK_EQ(scd4x_command(&dev, SCD4X_CMD_POWER_DOWN), SCD4X_OK);
    CHECK_EQ(scd4x_serial(&dev, &serial), SCD4X_E_BUS);
    CHECK_EQ(scd4x_wake_up(&dev), SCD4X_OK);
    g_now_us += SCD4X_WAKE_MS * 1000ull;
    CHECK_EQ(scd4x_serial(&dev, &serial), SCD4X_OK);

    /* A bad CRC in any word. */
    g_data = true;
    g_bad_crc_word = 2;
    CHECK_EQ(scd4x_read(&dev, &r), SCD4X_E_CRC);
    g_bad_crc_word = -1;

    g_present = false;
    CHECK_EQ(scd4x_command(&dev, SCD4X_CMD_START_PERIODIC), SCD4X_E_BUS);
    CHECK_EQ(scd4x_data_ready(&dev, &ready), SCD4X_E_BUS);

    TEST_MAIN_END();
}
