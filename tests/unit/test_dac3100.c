/*
 * test_dac3100.c (a copy of the driver repo's test_tlv320dac3100.c) — the driver against a fake chip: four pages of registers, a page
 * register, sticky flags cleared when read, and the gains-applied bits set by themselves.
 */
#include "test.h"
#include "tlv320dac3100.h"

#include <string.h>

static uint8_t g_reg[4][128];
static int g_page, g_waited, g_writes, g_present = 1;
static uint8_t g_last_reg[256], g_last_page[256];

static int fake_i2c(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                    size_t nrx)
{
    (void)ctx;
    if (!g_present || addr != DAC3100_ADDR || ntx < 1) {
        return -1;
    }
    uint8_t r = tx[0];
    for (size_t i = 1; i < ntx; i++, r++) {
        if (r == 0) {
            g_page = tx[i] & 3;
            continue;
        }
        if (g_page == 0 && r == 1 && (tx[i] & 1)) {
            memset(g_reg, 0, sizeof(g_reg));
            g_page = 0;
            continue;
        }
        g_reg[g_page][r & 127] = tx[i];
        if (g_writes < 256) {
            g_last_page[g_writes] = (uint8_t)g_page;
            g_last_reg[g_writes++] = r;
        }
    }
    for (size_t i = 0; i < nrx; i++) {
        uint8_t v = g_reg[g_page][(tx[0] + i) & 127];
        if (g_page == 1 && (tx[0] == 40 || tx[0] == 42)) {
            v |= 1; /* gains applied */
        }
        rx[i] = v;
        if (g_page == 0 && tx[0] == 44) {
            g_reg[0][44] = 0; /* sticky: cleared when read */
        }
    }
    return 0;
}

static void fake_wait(void *ctx, unsigned ms)
{
    (void)ctx;
    g_waited += (int)ms;
}

static const dac3100_bus_t k_bus = {NULL, fake_i2c, fake_wait};

/* Where in the log was (page, reg) first written? -1: never. */
static int when(int page, int reg)
{
    for (int i = 0; i < g_writes; i++) {
        if (g_last_page[i] == page && g_last_reg[i] == reg) {
            return i;
        }
    }
    return -1;
}

static void test_clocks(void)
{
    dac3100_clocks_t c;
    /* 48 kHz, BCLK = 32 x fs = 1.536 MHz */
    CHECK(dac3100_clocks(1536000, 48000, &c));
    uint64_t pll = (uint64_t)1536000 * c.r * c.j / c.p;
    CHECK_EQ(pll, c.pll_hz);
    CHECK(pll >= 80000000u && pll <= 110000000u);
    CHECK_EQ((uint64_t)c.ndac * c.mdac * c.dosr * 48000, pll);
    CHECK_EQ(c.dosr % 8, 0);
    CHECK((uint64_t)c.dosr * 48000 > 2800000u && (uint64_t)c.dosr * 48000 < 6200000u);
    CHECK(c.mdac * c.dosr / 32 >= 8);
    CHECK(1536000 / c.p >= 512000);
    CHECK(c.r * c.j >= 4 && c.r * c.j <= 259);
    /* 44.1 kHz and 16 kHz from their own bit clocks */
    CHECK(dac3100_clocks(1411200, 44100, &c));
    CHECK_EQ((uint64_t)c.ndac * c.mdac * c.dosr * 44100, (uint64_t)1411200 * c.r * c.j / c.p);
    CHECK(dac3100_clocks(512000, 16000, &c));
    CHECK(!dac3100_clocks(0, 48000, &c));
    CHECK(!dac3100_clocks(1000, 48000, &c)); /* too slow for the PLL's input */
}

static void test_start_stop(void)
{
    dac3100_t d;
    g_present = 0;
    CHECK_EQ(dac3100_init(&d, &k_bus), DAC3100_E_BUS);
    g_present = 1;
    CHECK_EQ(dac3100_init(&d, &k_bus), DAC3100_OK);
    CHECK_EQ(g_reg[3][16], 0x01); /* the jack's timer on the internal oscillator */

    g_writes = 0;
    g_waited = 0;
    CHECK_EQ(dac3100_clock(&d, 48000, 32), DAC3100_OK);
    CHECK_EQ(g_reg[0][4], 0x07);
    CHECK(g_reg[0][5] & 0x80);
    CHECK(g_reg[0][11] & 0x80);
    CHECK(g_reg[0][12] & 0x80);
    CHECK_EQ(g_reg[0][27], 0x00);
    CHECK(g_waited >= 10);
    /* D's MSB just before its LSB (Table 6-38), and the PLL powered after J and D */
    CHECK_EQ(when(0, 8), when(0, 7) + 1);
    CHECK(when(0, 5) > when(0, 8));
    CHECK(when(0, 11) > when(0, 5));

    g_writes = 0;
    CHECK_EQ(dac3100_start(&d, DAC3100_HEADPHONES), DAC3100_OK);
    CHECK_EQ(g_reg[1][31] & 0xC4, 0xC4);
    CHECK(!(g_reg[1][32] & 0x80));
    CHECK_EQ(g_reg[1][40] & 0x06, 0x06);
    CHECK_EQ(g_reg[0][63], 0xD4);
    CHECK(when(0, 63) > when(1, 31)); /* the drivers before the DACs (§6.3.10.14) */

    CHECK_EQ(dac3100_volume(&d, 100), DAC3100_OK);
    CHECK_EQ(g_reg[0][65], 0x00);
    CHECK_EQ(g_reg[0][64], 0x00);
    CHECK_EQ(dac3100_volume(&d, 0), DAC3100_OK);
    CHECK_EQ(g_reg[0][64], 0x0C);

    g_writes = 0;
    CHECK_EQ(dac3100_stop(&d), DAC3100_OK);
    CHECK(!(g_reg[0][63] & 0xC0));
    CHECK(!(g_reg[1][31] & 0xC0));
    CHECK(!(g_reg[0][5] & 0x80));
    CHECK(when(0, 5) > when(0, 63)); /* the PLL last */
    CHECK(when(0, 64) == 0);          /* muted first */

    CHECK_EQ(dac3100_start(&d, DAC3100_SPEAKER), DAC3100_OK);
    CHECK(g_reg[1][32] & 0x80);
    CHECK(!(g_reg[1][31] & 0xC0));
    CHECK_EQ(g_reg[1][32] & 0x7E, 0x06); /* reserved bits kept at their reset value */
    CHECK_EQ(dac3100_start(&d, (dac3100_out_t)7), DAC3100_E_ARG);
}

static void test_volume_code(void)
{
    CHECK_EQ(dac3100_volume_code(100), 0x00);
    CHECK_EQ((int8_t)dac3100_volume_code(1), -100); /* -50 dB */
    CHECK_EQ((int8_t)dac3100_volume_code(50), -51);
    CHECK_EQ(dac3100_volume_code(0), 0x81);
    CHECK_EQ(dac3100_volume_code(150), 0x00);
    for (int p = 2; p <= 100; p++) {
        CHECK((int8_t)dac3100_volume_code(p) >= (int8_t)dac3100_volume_code(p - 1));
    }
}

static void test_jack(void)
{
    dac3100_t d;
    CHECK_EQ(dac3100_init(&d, &k_bus), DAC3100_OK);
    CHECK_EQ(dac3100_jack_watch(&d, true), DAC3100_OK);
    CHECK_EQ(g_reg[0][67] & 0x80, 0x80);
    CHECK_EQ(g_reg[0][48], 0x80);
    CHECK_EQ(g_reg[0][51], 0x14);
    bool in = true;
    CHECK_EQ(dac3100_jack(&d, &in), DAC3100_OK);
    CHECK(!in);
    g_reg[0][44] = 0x10;
    g_reg[0][46] = 0x10;
    CHECK_EQ(dac3100_jack(&d, &in), DAC3100_OK);
    CHECK(in);
    CHECK_EQ(g_reg[0][44], 0); /* read, so cleared */
    CHECK_EQ(dac3100_jack_watch(&d, false), DAC3100_OK);
    CHECK_EQ(g_reg[0][51], 0x00);
}

int main(void)
{
    test_clocks();
    test_start_stop();
    test_volume_code();
    test_jack();
    TEST_MAIN_END();
}
