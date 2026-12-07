/*
 * maker_fake.c — the simulated Maker module (docs/maker.md): the two chips on its I2C,
 * answering as their datasheets say, so Lua apps (sdk/examples/meter.pda) drive them as
 * they would the real ones. Its UART is serial_fake.c.
 *
 *   ADS1115 at 0x49  TI SBAS444: pointer register, then conversion / config / thresholds,
 *                    16 bits MSB first. A single-shot conversion is done at once (the
 *                    real one takes 1/DR s); continuous mode converts on every read.
 *   TCA9534 at 0x20  TI SCPS197: input, output (0xFF at power-on), polarity, configuration
 *                    (0xFF: all inputs). An input that differs from what was last read
 *                    pulls EXP_INT until the input port is read again.
 *
 * Scripts: `exp insert maker`, `maker volts CH V`, `maker pin N 0|1|none`,
 * `maker pin N is 0|1|out0|out1` (sim/script.c).
 */
#include "maker_fake.h"

#include <math.h>
#include <string.h>

#include "sim.h"

static bool s_in, s_on;

/* The module's ID data (docs/maker.md "ID EEPROM"): A3 behind a 100k / 10k divider. */
static const uint32_t SCALE[4] = {1000, 1000, 1000, 11000};
static const char *const LABEL[4] = {"A0", "A1", "A2", "VIN"};

/* ---- ADS1115 ---- */
static uint8_t s_ptr;
static uint16_t s_cfg, s_lo, s_hi;
static int16_t s_conv;
static double s_volts[4]; /* at the terminals */

/* ---- TCA9534 ---- */
static uint8_t s_reg, s_out, s_pol, s_dir; /* s_dir: 1 = input */
static int s_ext[8];                       /* -1: nothing drives the pin (pulled up) */
static uint8_t s_last;                     /* the input port as last read */
static bool s_int;

static void ads_reset(void)
{
    s_ptr = 0;
    s_cfg = 0x8583;
    s_lo = 0x8000;
    s_hi = 0x7FFF;
    s_conv = 0;
}

static void tca_reset(void)
{
    s_reg = 0;
    s_out = 0xFF;
    s_pol = 0x00;
    s_dir = 0xFF;
    s_int = false;
}

void sim_maker_plugged(bool on)
{
    s_in = on;
    s_on = false;
    for (int i = 0; i < 8; i++) {
        s_ext[i] = -1;
    }
    ads_reset();
    tca_reset();
    s_last = 0xFF;
}

void sim_maker_power(bool on)
{
    if (on && !s_on) {
        ads_reset();
        tca_reset();
        s_last = 0xFF;
    }
    s_on = on && s_in;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

int sim_maker_id_data(uint8_t *out, int cap)
{
    uint8_t d[52] = {1, SIM_MAKER_ADS1115, SIM_MAKER_TCA9534, 0};
    for (int i = 0; i < 4; i++) {
        put32(d + 4 + 4 * i, SCALE[i]);
        strncpy((char *)d + 20 + 8 * i, LABEL[i], 8);
    }
    int n = cap < (int)sizeof(d) ? cap : (int)sizeof(d);
    memcpy(out, d, (size_t)n);
    return n;
}

void sim_maker_volts(int ch, double v)
{
    if (ch >= 0 && ch < 4) {
        s_volts[ch] = v;
    }
}

/* The voltage on the ADS1115's pin: after the divider, held within the supply by the
 * module's clamps (3.3 V + a diode drop). */
static double pin_volts(int ch)
{
    double v = s_volts[ch] * 1000.0 / SCALE[ch];
    return v > 3.6 ? 3.6 : v < -0.3 ? -0.3 : v;
}

static int16_t convert(void)
{
    static const double FSR[8] = {6.144, 4.096, 2.048, 1.024, 0.512, 0.256, 0.256, 0.256};
    static const int8_t POS[8] = {0, 0, 1, 2, 0, 1, 2, 3}, NEG[8] = {1, 3, 3, 3, -1, -1, -1, -1};
    int mux = (s_cfg >> 12) & 7;
    double v = pin_volts(POS[mux]) - (NEG[mux] >= 0 ? pin_volts(NEG[mux]) : 0.0);
    double code = round(v / FSR[(s_cfg >> 9) & 7] * 32768.0);
    return (int16_t)(code > 32767 ? 32767 : code < -32768 ? -32768 : code);
}

static int ads_i2c(const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (ntx >= 1) {
        s_ptr = tx[0] & 3;
    }
    if (ntx >= 3) {
        uint16_t v = (uint16_t)(tx[1] << 8 | tx[2]);
        if (s_ptr == 1) {
            s_cfg = v & 0x7FFF; /* OS reads back 1 once the conversion is done */
            if (v & 0x8000 || !(v & 0x0100)) {
                s_conv = convert();
            }
            s_cfg |= 0x8000;
        } else if (s_ptr == 2) {
            s_lo = v;
        } else if (s_ptr == 3) {
            s_hi = v;
        }
    }
    if (nrx > 0) {
        uint16_t v = s_ptr == 0   ? (uint16_t)(!(s_cfg & 0x0100) ? (s_conv = convert()) : s_conv)
                     : s_ptr == 1 ? s_cfg
                     : s_ptr == 2 ? s_lo
                                  : s_hi;
        for (int i = 0; i < nrx; i++) {
            rx[i] = i == 0 ? (uint8_t)(v >> 8) : i == 1 ? (uint8_t)v : 0xFF;
        }
    }
    return 0;
}

/* The level on each header pin: an output shows its latch, an input what drives it. */
static uint8_t levels(void)
{
    uint8_t v = 0;
    for (int i = 0; i < 8; i++) {
        int lvl = !(s_dir >> i & 1) ? (s_out >> i & 1) : s_ext[i] < 0 ? 1 : s_ext[i];
        v |= (uint8_t)(lvl << i);
    }
    return v;
}

static void check_int(void)
{
    if (s_on && !s_int && ((levels() ^ s_last) & s_dir)) {
        s_int = true;
        sim_exp_int();
    }
}

static int tca_i2c(const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (ntx >= 1) {
        s_reg = tx[0] & 3;
    }
    for (int i = 1; i < ntx; i++) { /* the register pointer stays (no auto-increment) */
        if (s_reg == 1) {
            s_out = tx[i];
        } else if (s_reg == 2) {
            s_pol = tx[i];
        } else if (s_reg == 3) {
            s_dir = tx[i];
        }
    }
    for (int i = 0; i < nrx; i++) {
        uint8_t v = s_reg == 0   ? (uint8_t)(levels() ^ s_pol)
                    : s_reg == 1 ? s_out
                    : s_reg == 2 ? s_pol
                                 : s_dir;
        if (s_reg == 0) {
            s_last = levels();
            s_int = false;
        }
        rx[i] = v;
    }
    if (ntx > 1) {
        check_int(); /* an output turned into an input may now read differently */
    }
    return 0;
}

void sim_maker_pin(int n, int level)
{
    if (n >= 0 && n < 8) {
        s_ext[n] = level < 0 ? -1 : level != 0;
        check_int();
    }
}

int sim_maker_pin_level(int n, bool *out)
{
    if (n < 0 || n > 7) {
        return 0;
    }
    if (out) {
        *out = s_on && !(s_dir >> n & 1);
    }
    return s_on ? levels() >> n & 1 : (s_ext[n] > 0);
}

int sim_maker_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!s_on) {
        return -1;
    }
    if (addr == SIM_MAKER_ADS1115) {
        return ads_i2c(tx, ntx, rx, nrx);
    }
    if (addr == SIM_MAKER_TCA9534) {
        return tca_i2c(tx, ntx, rx, nrx);
    }
    return -1;
}
