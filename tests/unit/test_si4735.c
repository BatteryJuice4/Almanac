/*
 * test_si4735.c — the Si4735 driver and RDS decoder (third_party/si4735-driver), copied from
 * https://github.com/BatteryJuice4/si4735-driver/test — MIT licence.
 * Against a fake Si4735 written from AN332: commands and responses (Section 4), CTS after
 * POWER_UP only after some polls (Table 31), STCINT after a tune, the property table, the RDS FIFO, ERR on a bad argument, and silence
 * in powerdown for anything but POWER_UP (Section 5.1.1, POWER_DOWN).
 */
#include <string.h>

#include "rds.h"
#include "si4735.h"
#include "test.h"

/* ---- The fake chip ---- */
static struct {
    bool up;
    int func;
    int cts_wait;       /* status reads before CTS */
    int stc_wait;       /* GET_INT_STATUS calls before STCINT */
    bool err;
    bool stc;
    uint16_t props[0x5000];
    uint16_t freq;
    uint8_t resp[16];
    int nresp;
    uint16_t fifo[8][4];
    int fifo_n;
    int writes, reads;
    uint8_t last_cmd[8];
} chip;

static bool station_at(uint16_t f)
{
    return chip.func == 0 ? (f == 9390 || f == 10110) : (f == 810 || f == 1010);
}

static void set_resp(const uint8_t *r, int n)
{
    memcpy(chip.resp + 1, r, (size_t)n);
    chip.nresp = n;
}

static void do_cmd(const uint8_t *tx, size_t n)
{
    memcpy(chip.last_cmd, tx, n < 8 ? n : 8);
    chip.err = false;
    chip.nresp = 0;
    if (!chip.up && tx[0] != SI4735_CMD_POWER_UP) {
        chip.cts_wait = 1 << 30; /* does not respond */
        return;
    }
    chip.cts_wait = 0;
    switch (tx[0]) {
    case SI4735_CMD_POWER_UP:
        CHECK_EQ(n, 3);
        chip.func = tx[1] & 15;
        chip.up = true;
        chip.cts_wait = 5;
        chip.props[SI4735_PROP_RX_VOLUME] = 63;
        chip.props[SI4735_PROP_FM_SEEK_BAND_BOTTOM] = 8750;
        chip.props[SI4735_PROP_FM_SEEK_BAND_TOP] = 10790;
        chip.props[SI4735_PROP_FM_SEEK_FREQ_SPACING] = 10;
        chip.props[SI4735_PROP_AM_SEEK_BAND_BOTTOM] = 520;
        chip.props[SI4735_PROP_AM_SEEK_BAND_TOP] = 1710;
        chip.props[SI4735_PROP_AM_SEEK_FREQ_SPACING] = 10;
        break;
    case SI4735_CMD_POWER_DOWN:
        chip.up = false;
        break;
    case SI4735_CMD_GET_REV: {
        static const uint8_t r[8] = {0x23, '6', '0', 0, 0, '6', '0', 'D'};
        set_resp(r, 8);
        break;
    }
    case SI4735_CMD_SET_PROPERTY:
        CHECK_EQ(n, 6);
        CHECK_EQ(tx[1], 0);
        chip.props[(tx[2] << 8 | tx[3]) % 0x5000] = (uint16_t)(tx[4] << 8 | tx[5]);
        chip.cts_wait = 3; /* tCOMP */
        break;
    case SI4735_CMD_GET_PROPERTY: {
        uint16_t v = chip.props[(tx[2] << 8 | tx[3]) % 0x5000];
        uint8_t r[3] = {0, (uint8_t)(v >> 8), (uint8_t)v};
        set_resp(r, 3);
        break;
    }
    case SI4735_CMD_GET_INT_STATUS:
        if (chip.stc_wait > 0 && --chip.stc_wait == 0) {
            chip.stc = true;
        }
        break;
    case SI4735_CMD_FM_TUNE_FREQ:
    case SI4735_CMD_AM_TUNE_FREQ: {
        bool fm = tx[0] == SI4735_CMD_FM_TUNE_FREQ;
        CHECK_EQ(n, fm ? 5u : 6u);
        if ((fm && chip.func != 0) || (!fm && chip.func != 1)) {
            chip.err = true;
            break;
        }
        uint16_t f = (uint16_t)(tx[2] << 8 | tx[3]);
        if (fm ? (f < 6400 || f > 10800) : (f < 149 || f > 23000)) {
            chip.err = true;
            break;
        }
        chip.freq = f;
        chip.stc = false;
        chip.stc_wait = 2;
        chip.fifo_n = 0;
        break;
    }
    case SI4735_CMD_FM_SEEK_START:
    case SI4735_CMD_AM_SEEK_START: {
        bool up = (tx[1] & 0x08) != 0;
        bool fm = chip.func == 0;
        uint16_t lo = chip.props[fm ? SI4735_PROP_FM_SEEK_BAND_BOTTOM : SI4735_PROP_AM_SEEK_BAND_BOTTOM];
        uint16_t hi = chip.props[fm ? SI4735_PROP_FM_SEEK_BAND_TOP : SI4735_PROP_AM_SEEK_BAND_TOP];
        uint16_t sp = chip.props[fm ? SI4735_PROP_FM_SEEK_FREQ_SPACING : SI4735_PROP_AM_SEEK_FREQ_SPACING];
        uint16_t f = chip.freq;
        for (;;) {
            f = (uint16_t)(up ? f + sp : f - sp);
            if (f > hi || f < lo) {
                f = up ? hi : lo;
                break;
            }
            if (station_at(f)) {
                break;
            }
        }
        chip.freq = f;
        chip.stc = false;
        chip.stc_wait = 3;
        break;
    }
    case SI4735_CMD_FM_TUNE_STATUS:
    case SI4735_CMD_AM_TUNE_STATUS: {
        bool valid = station_at(chip.freq);
        uint8_t r[7] = {(uint8_t)(valid ? 1 : 0), (uint8_t)(chip.freq >> 8), (uint8_t)chip.freq,
                        (uint8_t)(valid ? 45 : 8), (uint8_t)(valid ? 20 : 1), 0, 0};
        set_resp(r, 7);
        if (tx[1] & 1) {
            chip.stc = false;
        }
        break;
    }
    case SI4735_CMD_FM_RSQ_STATUS: {
        bool valid = station_at(chip.freq);
        uint8_t r[7] = {0, (uint8_t)(valid ? 1 : 8), (uint8_t)(valid ? 0x80 | 100 : 0),
                        (uint8_t)(valid ? 45 : 8), 20, 0, (uint8_t)-2};
        set_resp(r, 7);
        break;
    }
    case SI4735_CMD_AM_RSQ_STATUS: {
        uint8_t r[5] = {0, 1, 0, 30, 12};
        set_resp(r, 5);
        break;
    }
    case SI4735_CMD_FM_RDS_STATUS: {
        uint8_t r[12] = {0};
        r[1] = 1; /* RDSSYNC */
        r[2] = (uint8_t)chip.fifo_n;
        if (chip.fifo_n) {
            for (int i = 0; i < 4; i++) {
                r[3 + 2 * i] = (uint8_t)(chip.fifo[0][i] >> 8);
                r[4 + 2 * i] = (uint8_t)chip.fifo[0][i];
            }
            r[11] = 0x10; /* block B: 1-2 bits corrected */
            memmove(chip.fifo[0], chip.fifo[1], sizeof(chip.fifo[0]) * 7);
            chip.fifo_n--;
        }
        set_resp(r, 12);
        break;
    }
    default:
        chip.err = true;
    }
}

static int fake_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)ctx;
    if (addr != SI4735_ADDR_SEN_LOW) {
        return -1;
    }
    if (ntx) {
        chip.writes++;
        do_cmd(tx, ntx);
    }
    if (nrx) {
        chip.reads++;
        uint8_t st = 0;
        if (chip.cts_wait > 0) {
            chip.cts_wait--;
        } else {
            st = SI4735_ST_CTS | (chip.err ? SI4735_ST_ERR : 0) | (chip.stc ? SI4735_ST_STCINT : 0) |
                 (chip.fifo_n ? SI4735_ST_RDSINT : 0);
        }
        memset(rx, 0, nrx);
        rx[0] = st;
        if (st & SI4735_ST_CTS) {
            for (size_t i = 1; i < nrx && i <= (size_t)chip.nresp; i++) {
                rx[i] = chip.resp[i];
            }
        }
    }
    return 0;
}

static unsigned g_waited;
static void fake_delay(void *ctx, unsigned us)
{
    (void)ctx;
    g_waited += us;
}

static const si4735_bus_t BUS = {NULL, fake_xfer, fake_delay};

static void test_power_and_props(void)
{
    memset(&chip, 0, sizeof(chip));
    si4735_t dev = {&BUS, SI4735_ADDR_SEN_LOW, SI4735_OFF, 0, 0};

    /* Nothing but POWER_UP works while down, and the driver says so before sending. */
    CHECK_EQ(si4735_tune(&dev, 10110), SI4735_E_STATE);
    CHECK_EQ(chip.writes, 0);

    /* Split power-up: not ready until CTS. */
    CHECK_EQ(si4735_power_up_start(&dev, SI4735_FUNC_FM, SI4735_PU_XOSCEN, SI4735_OPMODE_ANALOG), SI4735_OK);
    CHECK_EQ(chip.last_cmd[1], 0x10);
    CHECK_EQ(chip.last_cmd[2], 0x05);
    int polls = 0;
    while (!si4735_ready(&dev) && polls < 20) {
        polls++;
    }
    CHECK_EQ(polls, 5);
    CHECK_EQ(dev.state, SI4735_FM);
    CHECK_EQ(si4735_power_up_start(&dev, SI4735_FUNC_AM, 0, SI4735_OPMODE_ANALOG), SI4735_E_STATE);

    si4735_rev_t rev;
    CHECK_EQ(si4735_get_rev(&dev, &rev), SI4735_OK);
    CHECK_EQ(rev.pn, 0x23);
    CHECK(!strcmp(rev.fw, "60"));
    CHECK_EQ(rev.chip_rev, 'D');

    /* SET_PROPERTY waits out tCOMP with the delay callback. */
    g_waited = 0;
    CHECK_EQ(si4735_volume(&dev, 40), SI4735_OK);
    CHECK_EQ(chip.props[SI4735_PROP_RX_VOLUME], 40);
    CHECK(g_waited >= 300);
    CHECK_EQ(si4735_volume(&dev, 64), SI4735_E_ARG);
    uint16_t v = 0;
    CHECK_EQ(si4735_get_property(&dev, SI4735_PROP_RX_VOLUME, &v), SI4735_OK);
    CHECK_EQ(v, 40);
    CHECK_EQ(si4735_mute(&dev, true), SI4735_OK);
    CHECK_EQ(chip.props[SI4735_PROP_RX_HARD_MUTE], 3);

    CHECK_EQ(si4735_power_down(&dev), SI4735_OK);
    CHECK_EQ(dev.state, SI4735_OFF);
    CHECK(!chip.up);
}

static void test_fm_tune_seek_rds(void)
{
    memset(&chip, 0, sizeof(chip));
    si4735_t dev = {&BUS, SI4735_ADDR_SEN_LOW, SI4735_OFF, 0, 0};
    CHECK_EQ(si4735_power_up(&dev, SI4735_FUNC_FM, 0, SI4735_OPMODE_ANALOG), SI4735_OK);
    CHECK_EQ(si4735_set_band(&dev, 8750, 10800, 20), SI4735_OK);
    CHECK_EQ(chip.props[SI4735_PROP_FM_SEEK_FREQ_SPACING], 20);
    CHECK_EQ(si4735_set_band(&dev, 10800, 8750, 20), SI4735_E_ARG);

    CHECK_EQ(si4735_tune(&dev, 5000), SI4735_E_ARG);
    CHECK_EQ(si4735_tune(&dev, 8790), SI4735_OK);
    bool done = true;
    CHECK_EQ(si4735_tune_done(&dev, &done), SI4735_OK);
    CHECK(!done);
    CHECK_EQ(si4735_tune_done(&dev, &done), SI4735_OK);
    CHECK(done);
    si4735_tune_t t;
    CHECK_EQ(si4735_tune_status(&dev, false, &t), SI4735_OK);
    CHECK_EQ(t.freq, 8790);
    CHECK(!t.valid);
    CHECK(!chip.stc); /* INTACK cleared it */

    CHECK_EQ(si4735_seek(&dev, true, false), SI4735_OK);
    CHECK_EQ(chip.last_cmd[1], 0x08);
    for (int i = 0; i < 3; i++) {
        CHECK_EQ(si4735_tune_done(&dev, &done), SI4735_OK);
    }
    CHECK(done);
    CHECK_EQ(si4735_tune_status(&dev, false, &t), SI4735_OK);
    CHECK_EQ(t.freq, 9390);
    CHECK(t.valid);
    CHECK_EQ(t.rssi, 45);

    si4735_rsq_t q;
    CHECK_EQ(si4735_rsq(&dev, &q), SI4735_OK);
    CHECK(q.valid);
    CHECK(q.stereo);
    CHECK_EQ(q.blend, 100);
    CHECK_EQ(q.freq_off, -2);

    /* RDS: two groups waiting. */
    CHECK_EQ(si4735_rds_enable(&dev, true), SI4735_OK);
    CHECK_EQ(chip.props[SI4735_PROP_FM_RDS_CONFIG], 0xAA01);
    uint16_t g1[4] = {0x1234, 0x0400, 0, 0x414C}, g2[4] = {0x1234, 0x0401, 0, 0x4D41};
    memcpy(chip.fifo[0], g1, sizeof(g1));
    memcpy(chip.fifo[1], g2, sizeof(g2));
    chip.fifo_n = 2;
    si4735_rds_group_t g;
    CHECK_EQ(si4735_rds_read(&dev, &g), 2);
    CHECK_EQ(g.block[0], 0x1234);
    CHECK_EQ(g.block[3], 0x414C);
    CHECK_EQ(g.errors[0], 0);
    CHECK_EQ(g.errors[1], 1);
    CHECK(g.sync);
    CHECK_EQ(si4735_rds_read(&dev, &g), 1);
    CHECK_EQ(g.block[3], 0x4D41);
    CHECK_EQ(si4735_rds_read(&dev, &g), 0);

    /* The chip's ERR comes back as SI4735_E_ERR (AM command in FM). */
    uint8_t bad[6] = {SI4735_CMD_AM_TUNE_FREQ, 0, 0x03, 0x2A, 0, 0};
    CHECK_EQ(si4735_command(&dev, bad, 6, NULL, 0, 1000), SI4735_E_ERR);

    /* Change to AM: power down, power up the other function. */
    CHECK_EQ(si4735_power_down(&dev), SI4735_OK);
    CHECK_EQ(si4735_power_up(&dev, SI4735_FUNC_AM, 0, SI4735_OPMODE_ANALOG), SI4735_OK);
    CHECK_EQ(dev.state, SI4735_AM);
    CHECK_EQ(si4735_rds_enable(&dev, true), SI4735_E_STATE);
    CHECK_EQ(si4735_tune(&dev, 800), SI4735_OK);
    CHECK_EQ(chip.last_cmd[0], SI4735_CMD_AM_TUNE_FREQ);
    CHECK_EQ(si4735_seek(&dev, true, true), SI4735_OK);
    CHECK_EQ(chip.last_cmd[1], 0x0C);
    for (int i = 0; i < 3; i++) {
        CHECK_EQ(si4735_tune_done(&dev, &done), SI4735_OK);
    }
    CHECK_EQ(si4735_tune_status(&dev, false, &t), SI4735_OK);
    CHECK_EQ(t.freq, 810);
    CHECK_EQ(si4735_rsq(&dev, &q), SI4735_OK);
    CHECK_EQ(q.rssi, 30);
    CHECK(!q.stereo);

    /* A chip that stops answering. */
    si4735_t gone = {&BUS, SI4735_ADDR_SEN_HIGH, SI4735_OFF, 0, 0};
    CHECK_EQ(si4735_power_up(&gone, SI4735_FUNC_FM, 0, SI4735_OPMODE_ANALOG), SI4735_E_BUS);
}

static void group(rds_t *r, uint16_t a, uint16_t b, uint16_t c, uint16_t d, int eb)
{
    uint16_t blk[4] = {a, b, c, d};
    uint8_t err[4] = {0, (uint8_t)eb, 0, 0};
    rds_group(r, blk, err);
}

static void test_rds_decoder(void)
{
    rds_t r;
    rds_reset(&r);
    /* PS "ALMANAC!" in four 0A groups, PTY 10 (Pop Music), TP. */
    const char *ps = "ALMANAC!";
    for (int s = 0; s < 4; s++) {
        group(&r, 0xC201, (uint16_t)(0x0000 | 0x0400 | (10 << 5) | s), 0, (uint16_t)(ps[2 * s] << 8 | ps[2 * s + 1]), 0);
    }
    CHECK(!strcmp(r.ps, "ALMANAC!"));
    CHECK_EQ(r.pi, 0xC201);
    CHECK_EQ(r.pty, 10);
    CHECK(r.tp);
    uint8_t ch = rds_take_changes(&r);
    CHECK(ch & RDS_CHANGED_PS);
    CHECK(ch & RDS_CHANGED_PTY);
    CHECK(!strcmp(rds_pty_name(10, false), "Pop Music"));
    CHECK(!strcmp(rds_pty_name(10, true), "Country"));

    /* A noisy segment (corrected errors) needs to come twice. */
    group(&r, 0xC201, (uint16_t)(0x0400 | (10 << 5) | 0), 0, ('X' << 8) | 'Y', 1);
    CHECK(!strcmp(r.ps, "ALMANAC!"));
    group(&r, 0xC201, (uint16_t)(0x0400 | (10 << 5) | 0), 0, ('X' << 8) | 'Y', 1);
    CHECK(!strcmp(r.ps, "XYMANAC!"));
    /* An uncorrectable block B is never used. */
    group(&r, 0xC201, (uint16_t)(0x0400 | (10 << 5) | 1), 0, ('Q' << 8) | 'Q', 3);
    CHECK(!strcmp(r.ps, "XYMANAC!"));

    /* Radio text 2A: "Hello radio" then 0x0D. */
    const char *rt = "Hello radio\r   ";
    for (int s = 0; s < 3; s++) {
        uint16_t c = (uint16_t)(rt[4 * s] << 8 | rt[4 * s + 1]);
        uint16_t d = (uint16_t)(rt[4 * s + 2] << 8 | rt[4 * s + 3]);
        group(&r, 0xC201, (uint16_t)(0x2000 | (10 << 5) | s), c, d, 0);
    }
    CHECK(!strcmp(r.rt, "Hello radio"));
    CHECK(r.rt_done);
    /* The A/B flag flips: a new text. */
    group(&r, 0xC201, (uint16_t)(0x2000 | 0x10 | (10 << 5) | 1), ('n' << 8) | 'e', ('w' << 8) | '!', 0);
    CHECK(!strcmp(r.rt, "    new!"));
    CHECK(!r.rt_done);

    /* Clock time 4A: MJD 51544 (2000-01-01), 13:45 UTC, +1 h. */
    uint32_t mjd = 51544;
    uint16_t b = (uint16_t)(0x4000 | (10 << 5) | (mjd >> 15));
    uint16_t c = (uint16_t)(((mjd & 0x7FFF) << 1) | (13 >> 4));
    uint16_t d = (uint16_t)(((13 & 15) << 12) | (45 << 6) | 2);
    group(&r, 0xC201, b, c, d, 0);
    CHECK(r.has_time);
    CHECK_EQ(r.ct_hour, 13);
    CHECK_EQ(r.ct_minute, 45);
    CHECK_EQ(r.ct_offset_min, 60);
    int y, m, dd;
    CHECK(rds_date(&r, &y, &m, &dd));
    CHECK_EQ(y, 2000);
    CHECK_EQ(m, 1);
    CHECK_EQ(dd, 1);
    r.ct_mjd = 61034; /* 2025-12-25 */
    CHECK(rds_date(&r, &y, &m, &dd));
    CHECK_EQ(y, 2025);
    CHECK_EQ(m, 12);
    CHECK_EQ(dd, 25);

    /* Another station (PI) starts afresh. */
    group(&r, 0x1111, (uint16_t)(0x0000 | 3), 0, ('Z' << 8) | 'Z', 0);
    CHECK_EQ(r.pi, 0x1111);
    CHECK(!strcmp(r.ps, ""));
    CHECK(!strcmp(r.rt, ""));
}

int main(void)
{
    test_power_and_props();
    test_fm_tune_seek_rds();
    test_rds_decoder();
    TEST_MAIN_END();
}
