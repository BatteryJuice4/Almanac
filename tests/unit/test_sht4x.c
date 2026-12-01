/*
 * test_sht4x.c — the SHT4x driver (src/sht4x.c) against a fake sensor.
 * https://github.com/BatteryJuice4/sht4x-driver — MIT licence.
 *
 * The fake follows the datasheet (Version 6.4): one-byte commands (Table 8), a NACK to a
 * read before the measurement time has passed (Table 5), 6-byte answers with CRC-8 per
 * word (Section 4.4).
 */
#include <string.h>

#include "sht4x.h"
#include "test.h"

static uint64_t g_now_us, g_ready_at_us;
static uint8_t g_cmd;
static uint16_t g_t_raw = 0x6666, g_rh_raw = 0x8000;
static bool g_present = true, g_bad_crc;
static int g_reads;

static uint8_t crc8(const uint8_t *d, int n) /* independent of the driver's */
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

static int xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)ctx;
    if (!g_present || addr != SHT4X_ADDR_A) {
        return -1;
    }
    if (ntx) {
        CHECK_EQ(ntx, 1);
        CHECK_EQ(nrx, 0);
        g_cmd = tx[0];
        uint64_t wait = g_cmd == 0xFD ? 6900 : g_cmd == 0xF6 ? 3700 : g_cmd == 0xE0 ? 1300 : 0;
        g_ready_at_us = g_now_us + wait; /* typical times: the driver waits the maximum */
        return 0;
    }
    if (g_now_us < g_ready_at_us) {
        return -1; /* still measuring: NACK */
    }
    CHECK_EQ(nrx, 6);
    g_reads++;
    if (g_cmd == 0x89) {
        put_word(rx, 0x1234);
        put_word(rx + 3, 0xABCD);
    } else {
        put_word(rx, g_t_raw);
        put_word(rx + 3, g_rh_raw);
    }
    if (g_bad_crc) {
        rx[5] ^= 1;
    }
    return 0;
}

static void delay_us(void *ctx, unsigned us)
{
    (void)ctx;
    g_now_us += us;
}

static const sht4x_bus_t bus = {NULL, xfer, delay_us};

int main(void)
{
    sht4x_t dev = {&bus, SHT4X_ADDR_A};

    /* The datasheet's CRC example. */
    const uint8_t beef[] = {0xBE, 0xEF};
    CHECK_EQ(sht4x_crc(beef, 2), 0x92);

    /* Conversions (Section 4.6): ends of the range, and the middle. */
    CHECK_EQ(sht4x_temp_mdeg_c(0), -45000);
    CHECK_EQ(sht4x_temp_mdeg_c(65535), 130000);
    CHECK_EQ(sht4x_temp_mdeg_c(0x6666), 25000); /* 26214/65535 * 175 - 45 = 25.000 */
    CHECK_EQ(sht4x_rh_mpct(0), 0);             /* -6 %RH clipped */
    CHECK_EQ(sht4x_rh_mpct(65535), 100000);    /* 119 %RH clipped */
    CHECK_EQ(sht4x_rh_mpct(0x8000), 56501);    /* 32768/65535 * 125 - 6 = 56.50095 */

    /* A whole measurement at each precision. */
    int32_t t = 0, rh = 0;
    CHECK_EQ(sht4x_measure(&dev, SHT4X_HIGH, &t, &rh), SHT4X_OK);
    CHECK_EQ(g_cmd, 0xFD);
    CHECK_EQ(t, 25000);
    CHECK_EQ(rh, 56501);
    CHECK_EQ(sht4x_measure(&dev, SHT4X_MEDIUM, &t, NULL), SHT4X_OK);
    CHECK_EQ(g_cmd, 0xF6);
    CHECK_EQ(sht4x_measure(&dev, SHT4X_LOW, NULL, &rh), SHT4X_OK);
    CHECK_EQ(g_cmd, 0xE0);

    /* Split: fetching too early is a NACK, after the wait it works. */
    CHECK_EQ(sht4x_start(&dev, SHT4X_HIGH), SHT4X_OK);
    CHECK_EQ(sht4x_fetch(&dev, &t, &rh), SHT4X_E_BUS);
    g_now_us += sht4x_wait_us(SHT4X_HIGH);
    g_t_raw = 0x5000;
    CHECK_EQ(sht4x_fetch(&dev, &t, &rh), SHT4X_OK);
    CHECK_EQ(t, sht4x_temp_mdeg_c(0x5000));
    CHECK(t > 9600 && t < 9800); /* 20480/65535*175-45 = 9.688 °C */

    /* Serial number and reset. */
    uint32_t serial = 0;
    CHECK_EQ(sht4x_serial(&dev, &serial), SHT4X_OK);
    CHECK_EQ(serial, 0x1234ABCDu);
    uint64_t before = g_now_us;
    CHECK_EQ(sht4x_reset(&dev), SHT4X_OK);
    CHECK_EQ(g_cmd, 0x94);
    CHECK(g_now_us - before >= 1000);

    /* A bad CRC is reported and the outputs left alone. */
    g_bad_crc = true;
    t = 1;
    CHECK_EQ(sht4x_measure(&dev, SHT4X_HIGH, &t, &rh), SHT4X_E_CRC);
    CHECK_EQ(t, 1);
    g_bad_crc = false;

    /* No sensor. */
    g_present = false;
    CHECK_EQ(sht4x_measure(&dev, SHT4X_HIGH, &t, &rh), SHT4X_E_BUS);
    CHECK_EQ(sht4x_reset(&dev), SHT4X_E_BUS);

    TEST_MAIN_END();
}
