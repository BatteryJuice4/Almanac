/*
 * test_tsc2007.c — the TSC2007 driver (src/tsc2007.c) against a fake chip.
 * https://github.com/BatteryJuice4/tsc2007-driver — MIT licence.
 *
 * The fake follows SBAS405A: one command byte per write (Table 2/3), results read MSB
 * first as D11-D4 then D3-D0 0000 (Figure 32), one byte in 8-bit mode, PENIRQ working only
 * when the last command had PD0 = 0. It models a panel touched at a raw point with a given
 * touch resistance (Z1/Z2 from Equation 1) and checks that each read comes at least the
 * conversion time after its command.
 */
#include <string.h>

#include "test.h"
#include "tsc2007.h"

#define ADDR 0x48

static bool g_present = true;
static uint8_t g_last_cmd = 0xFF;
static uint8_t g_setup = 0xFF;
static int g_cmds;
static uint64_t g_now_us, g_cmd_at_us;
static bool g_read_too_soon, g_extra_bytes;
static uint16_t g_result;

/* The panel. */
static bool g_touched;
static uint16_t g_px = 1000, g_py = 3000;
static uint32_t g_rt = 600;    /* touch resistance */
static uint16_t g_xplate = 400; /* X-plate resistance */
static uint16_t g_temp0 = 1234;

static uint16_t fake_convert(unsigned fn)
{
    switch (fn) {
    case TSC2007_X:
        return g_touched ? g_px : 0;
    case TSC2007_Y:
        return g_touched ? g_py : 0;
    case TSC2007_Z1:
        return g_touched ? 300 : 0;
    case TSC2007_Z2: {
        if (!g_touched) {
            return 4095;
        }
        /* Rt = Rx * X/4096 * (Z2/Z1 - 1)  ->  Z2 = Z1 * (1 + Rt*4096 / (Rx*X)) */
        uint64_t z2 = 300u + (uint64_t)300u * g_rt * 4096u / ((uint64_t)g_xplate * g_px);
        return (uint16_t)(z2 > 4095 ? 4095 : z2);
    }
    case TSC2007_TEMP0:
        return g_temp0;
    default:
        return 0x555;
    }
}

static int f_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)ctx;
    if (!g_present || addr != ADDR) {
        return -1;
    }
    if (ntx) {
        if (ntx > 1) {
            g_extra_bytes = true; /* the chip NACKs further command bytes */
        }
        uint8_t c = tx[0];
        unsigned fn = c >> 4;
        if (fn == TSC2007_SETUP) {
            g_setup = c & 0x0F;
        } else {
            g_last_cmd = c;
            g_result = fake_convert(fn);
            if (c & 0x02) {
                g_result >>= 4; /* 8-bit mode */
            }
        }
        g_cmds++;
        g_cmd_at_us = g_now_us;
    }
    if (nrx) {
        unsigned need = (g_last_cmd & 0x02) ? 32u : 74u;
        if (g_now_us - g_cmd_at_us < need) {
            g_read_too_soon = true;
        }
        if (g_last_cmd & 0x02) {
            rx[0] = (uint8_t)g_result;
            if (nrx > 1) {
                rx[1] = 0xFF; /* 8-bit mode needs one byte (8-Bit Conversion) */
                g_extra_bytes = true;
            }
        } else {
            rx[0] = (uint8_t)(g_result >> 4);
            if (nrx > 1) {
                rx[1] = (uint8_t)((g_result & 0x0F) << 4);
            }
        }
    }
    return 0;
}

static void f_delay(void *ctx, unsigned us)
{
    (void)ctx;
    g_now_us += us;
}

static const tsc2007_bus_t g_bus = {NULL, f_xfer, f_delay};

/* PENIRQ works when the last conversion command had PD0 = 0. */
static bool penirq_armed(void)
{
    return (g_last_cmd & 0x04) == 0;
}

int main(void)
{
    tsc2007_t d = {.bus = &g_bus, .addr = TSC2007_ADDR(0, 0), .x_plate_ohms = 400};
    CHECK_EQ(TSC2007_ADDR(0, 0), 0x48);
    CHECK_EQ(TSC2007_ADDR(1, 0), 0x4A);
    CHECK_EQ(TSC2007_ADDR(1, 1), 0x4B);

    /* ---- init: setup command, then a PD = 00 command ---- */
    CHECK_EQ(tsc2007_init(&d, TSC2007_SETUP_RIRQ_90K), TSC2007_OK);
    CHECK_EQ(g_setup, TSC2007_SETUP_RIRQ_90K);
    CHECK_EQ(g_last_cmd & 0x0C, 0); /* lowest power, PENIRQ on */
    CHECK(penirq_armed());
    CHECK_EQ(tsc2007_init(&d, 0x10), TSC2007_E_ARG);
    g_present = false;
    CHECK_EQ(tsc2007_init(&d, 0), TSC2007_E_BUS);
    g_present = true;

    /* ---- one measurement: the command byte, a wait, 12 bits MSB first ---- */
    uint16_t v = 0;
    CHECK_EQ(tsc2007_measure(&d, TSC2007_TEMP0, TSC2007_PD_IRQ, &v), TSC2007_OK);
    CHECK_EQ(v, 1234);
    CHECK_EQ(g_last_cmd, 0x00);
    CHECK(!g_read_too_soon);
    CHECK_EQ(tsc2007_measure(&d, TSC2007_SETUP, TSC2007_PD_IRQ, &v), TSC2007_E_ARG);
    CHECK_EQ(TSC2007_CMD(TSC2007_X, TSC2007_PD_ADC_ON, 0), 0xC4);
    CHECK_EQ(TSC2007_CMD(TSC2007_Z2, TSC2007_PD_IRQ, 1), 0xF2);

    /* ---- a touch: X, Y, Z1, Z2, pressure; PENIRQ on again at the end ---- */
    g_touched = true;
    tsc2007_sample_t s;
    int before = g_cmds;
    CHECK_EQ(tsc2007_read(&d, &s), TSC2007_OK);
    CHECK_EQ(g_cmds - before, 4);
    CHECK_EQ(s.x, 1000);
    CHECK_EQ(s.y, 3000);
    CHECK_EQ(s.z1, 300);
    CHECK(s.r_touch >= 590 && s.r_touch <= 610); /* 600 within Z2's rounding */
    CHECK(penirq_armed());
    CHECK(!g_read_too_soon);
    CHECK(!g_extra_bytes);

    /* harder press, lower resistance */
    g_rt = 200;
    CHECK_EQ(tsc2007_read(&d, &s), TSC2007_OK);
    CHECK(s.r_touch >= 190 && s.r_touch <= 210);

    /* no contact: Z1 = 0 */
    g_touched = false;
    CHECK_EQ(tsc2007_read(&d, &s), TSC2007_OK);
    CHECK_EQ(s.z1, 0);
    CHECK_EQ(s.r_touch, UINT32_MAX);

    /* ---- 8-bit mode: one byte read, scaled back to 12 bits ---- */
    d.fast8 = true;
    g_touched = true;
    g_rt = 600;
    CHECK_EQ(tsc2007_read(&d, &s), TSC2007_OK);
    CHECK_EQ(s.x, (1000 >> 4) << 4);
    CHECK_EQ(s.y, (3000 >> 4) << 4);
    CHECK(!g_read_too_soon);
    CHECK(penirq_armed());
    CHECK_EQ(g_last_cmd & 0x02, 0x02);
    CHECK(!g_extra_bytes);
    d.fast8 = false;

    /* ---- Equation 1 directly ---- */
    CHECK_EQ(tsc2007_r_touch(400, 2048, 1000, 2000), 200); /* 400 * 0.5 * (2 - 1) */
    CHECK_EQ(tsc2007_r_touch(400, 2048, 0, 2000), UINT32_MAX);
    CHECK_EQ(tsc2007_r_touch(400, 2048, 1000, 1000), 0);

    /* ---- calibration: a panel mounted rotated and mirrored, with offsets ---- */
    /* Truth: screen x = 250 - raw_y * 0.06, screen y = raw_x * 0.08 - 10 (axes swapped). */
#define TRUE_X(rx, ry) (250.0 - (ry) * 0.06)
#define TRUE_Y(rx, ry) ((rx) * 0.08 - 10.0)
    int32_t rx[3] = {500, 3600, 2000}, ry[3] = {400, 900, 3700}, sx[3], sy[3];
    for (int i = 0; i < 3; i++) {
        sx[i] = (int32_t)(TRUE_X(rx[i], ry[i]) + 0.5);
        sy[i] = (int32_t)(TRUE_Y(rx[i], ry[i]) + 0.5);
    }
    tsc2007_cal_t cal;
    CHECK_EQ(tsc2007_cal_compute(rx, ry, sx, sy, &cal), TSC2007_OK);
    bool cal_ok = true;
    for (int32_t qx = 0; qx < 4096; qx += 455) {
        for (int32_t qy = 0; qy < 4096; qy += 455) {
            int32_t x, y;
            tsc2007_cal_apply(&cal, qx, qy, &x, &y);
            double ex = TRUE_X(qx, qy), ey = TRUE_Y(qx, qy);
            cal_ok &= x >= ex - 1.5 && x <= ex + 1.5 && y >= ey - 1.5 && y <= ey + 1.5;
        }
    }
    CHECK(cal_ok);
    /* the three points themselves come back exactly */
    for (int i = 0; i < 3; i++) {
        int32_t x, y;
        tsc2007_cal_apply(&cal, rx[i], ry[i], &x, &y);
        CHECK_EQ(x, sx[i]);
        CHECK_EQ(y, sy[i]);
    }
    /* three points in a line cannot calibrate */
    int32_t lx[3] = {100, 200, 300}, ly[3] = {100, 200, 300};
    CHECK_EQ(tsc2007_cal_compute(lx, ly, sx, sy, &cal), TSC2007_E_ARG);
    /* default: full raw range over the screen */
    tsc2007_cal_default(&cal, 240, 320);
    int32_t x, y;
    tsc2007_cal_apply(&cal, 2048, 4095, &x, &y);
    CHECK_EQ(x, 120);
    CHECK_EQ(y, 320);
    tsc2007_cal_apply(&cal, 0, 0, &x, &y);
    CHECK_EQ(x, 0);
    CHECK_EQ(y, 0);
    /* negative results round correctly */
    tsc2007_cal_t neg = {.a = -1, .b = 0, .c = 0, .d = 0, .e = 1, .f = 0, .div = 2};
    tsc2007_cal_apply(&neg, 3, 3, &x, &y);
    CHECK_EQ(x, -2); /* -1.5 rounds away from zero */
    CHECK_EQ(y, 2);

    TEST_MAIN_END();
}
