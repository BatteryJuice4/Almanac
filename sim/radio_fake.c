/*
 * radio_fake.c — a simulated Si4735 radio receiver on I2C (os/radio.h), answering as AN332
 * says (Skyworks 207003A, 2024), so the real driver (third_party/si4735-driver) runs against
 * it: commands and a status byte with CTS / ERR / RDSINT / STCINT, CTS 110 ms after
 * POWER_UP, STCINT 60 ms (FM) or 80 ms (AM) after a tune and that long per channel a seek
 * passes, the seek band properties, RSSI/SNR/stereo, and an RDS FIFO (25 groups) filled at
 * RDS's 11.4 groups a second with each station's name (0A), radio text (2A) and clock (4A).
 * In powerdown it answers nothing but POWER_UP (the status byte reads 0: no CTS).
 *
 * The stations are made up. Scripts: `radio clear`, `radio add fm 101100 50 NAME text...`
 * (name "-" for none, '_' in it a space), `exp insert radio`, `part builtin radio`.
 */
#include "radio_fake.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"

#define STATIONS 24
#define FIFO     25

typedef struct {
    char band; /* 'f' FM, 'a' the AM function (AM, SW, LW) */
    uint32_t khz;
    int rssi;
    char name[9];
    char text[65];
    int pty;
    uint16_t pi;
} station_t;

static station_t s_st[STATIONS] = {
    {'f', 88500, 42, "MEADOW", "Morning jazz with Rosa until ten", 14, 0xA101},
    {'f', 93900, 55, "HARBOR", "Harbor Radio - news on the hour, every hour", 1, 0xA102},
    {'f', 101100, 61, "NIGHTOWL", "Now playing: The Lanterns - Paper Moon", 10, 0xA103},
    {'f', 104300, 30, "", "", 0, 0},
    {'a', 810, 48, "", "", 0, 0},
    {'a', 1010, 36, "", "", 0, 0},
    {'a', 1520, 25, "", "", 0, 0},
    {'a', 9580, 33, "", "", 0, 0},
    {'a', 15200, 28, "", "", 0, 0},
    {'a', 198, 40, "", "", 0, 0},
};
static int s_n = 10;

static struct {
    bool plugged, up;
    int func; /* 0 FM, 1 AM */
    uint64_t cts_at;
    uint64_t stc_at; /* 0: none pending */
    bool stc, err;
    uint8_t resp[16];
    int nresp;
    uint32_t freq; /* chip units */
    bool bltf;
    uint16_t prop_val[64];
    uint16_t prop_key[64];
    int nprops;
    /* RDS */
    uint16_t fifo[FIFO][4];
    int fifo_n;
    uint64_t rds_last_ms;
    int rds_seq;
} f;

static int s_volume = -1;
static bool s_muted;

void sim_radio_plugged(bool on)
{
    bool was = f.plugged;
    memset(&f, 0, sizeof(f));
    f.plugged = on;
    (void)was;
}

void sim_radio_clear(void)
{
    s_n = 0;
}

void sim_radio_add(char band, uint32_t khz, int rssi, const char *name, const char *text, int pty)
{
    if (s_n >= STATIONS) {
        return;
    }
    station_t *t = &s_st[s_n];
    memset(t, 0, sizeof(*t));
    t->band = band == 'f' ? 'f' : 'a';
    t->khz = khz;
    t->rssi = rssi;
    snprintf(t->name, sizeof(t->name), "%s", name ? name : "");
    snprintf(t->text, sizeof(t->text), "%s", text ? text : "");
    t->pty = pty;
    t->pi = t->name[0] ? (uint16_t)(0xB000 + s_n) : 0;
    s_n++;
}

int sim_radio_volume(void)
{
    return s_volume;
}

bool sim_radio_muted(void)
{
    return s_muted;
}

void sim_radio_describe(char *out, int cap)
{
    if (!f.plugged || !f.up) {
        snprintf(out, (size_t)cap, "off");
    } else {
        snprintf(out, (size_t)cap, "%s %lu", f.func == 0 ? "fm" : "am",
                 (unsigned long)(f.func == 0 ? f.freq * 10u : f.freq));
    }
}

/* ---- Properties ---- */

static uint16_t prop_get(uint16_t key, uint16_t def)
{
    for (int i = 0; i < f.nprops; i++) {
        if (f.prop_key[i] == key) {
            return f.prop_val[i];
        }
    }
    return def;
}

static void prop_set(uint16_t key, uint16_t v)
{
    for (int i = 0; i < f.nprops; i++) {
        if (f.prop_key[i] == key) {
            f.prop_val[i] = v;
            return;
        }
    }
    if (f.nprops < 64) {
        f.prop_key[f.nprops] = key;
        f.prop_val[f.nprops++] = v;
    }
}

static uint16_t band_lo(void)
{
    return f.func == 0 ? prop_get(0x1400, 8750) : prop_get(0x3400, 520);
}

static uint16_t band_hi(void)
{
    return f.func == 0 ? prop_get(0x1401, 10790) : prop_get(0x3401, 1710);
}

static uint16_t band_step(void)
{
    return f.func == 0 ? prop_get(0x1402, 10) : prop_get(0x3402, 10);
}

/* ---- Stations ---- */

static const station_t *station_at(uint32_t chip_freq)
{
    for (int i = 0; i < s_n; i++) {
        const station_t *t = &s_st[i];
        if (f.func == 0 && t->band == 'f' && t->khz == chip_freq * 10u) {
            return t;
        }
        if (f.func == 1 && t->band == 'a' && t->khz == chip_freq) {
            return t;
        }
    }
    return NULL;
}

static bool valid_station(const station_t *t)
{
    uint16_t rssi_min = f.func == 0 ? prop_get(0x1404, 20) : prop_get(0x3404, 25);
    return t && t->rssi >= rssi_min;
}

static void set_resp(const uint8_t *r, int n)
{
    memcpy(f.resp + 1, r, (size_t)n);
    f.nresp = n;
}

/* ---- RDS: groups due since the last look, at 11.4 a second ---- */

static void rds_push(uint16_t a, uint16_t b, uint16_t c, uint16_t d)
{
    if (f.fifo_n == FIFO) { /* overrun: the oldest goes (GRPLOST) */
        memmove(f.fifo[0], f.fifo[1], sizeof(f.fifo[0]) * (FIFO - 1));
        f.fifo_n--;
    }
    f.fifo[f.fifo_n][0] = a;
    f.fifo[f.fifo_n][1] = b;
    f.fifo[f.fifo_n][2] = c;
    f.fifo[f.fifo_n][3] = d;
    f.fifo_n++;
}

static void rds_make(const station_t *t)
{
    /* A cycle: PS (4 groups), a text segment, PS again, ... and the clock now and then. */
    int i = f.rds_seq++;
    uint16_t bbase = (uint16_t)((t->pty & 31) << 5);
    int tl = (int)strlen(t->text);
    int segs = tl ? (tl + 1 + 3) / 4 : 0; /* with the 0x0D */
    if (segs > 16) {
        segs = 16;
    }
    if (i % 40 == 39) { /* 4A clock time from the host's clock: UTC */
        int64_t now = hal_rtc_get();
        uint32_t mjd = (uint32_t)(now / 86400 + 40587);
        int hh = (int)(now % 86400 / 3600), mm = (int)(now % 3600 / 60);
        uint16_t b = (uint16_t)(0x4000 | bbase | (mjd >> 15));
        uint16_t c = (uint16_t)(((mjd & 0x7FFF) << 1) | (hh >> 4));
        uint16_t d = (uint16_t)(((hh & 15) << 12) | (mm << 6));
        rds_push(t->pi, b, c, d);
        return;
    }
    if (i % 2 == 0 || !segs) {
        int seg = (i / 2) % 4;
        char ps[8];
        memset(ps, ' ', 8);
        memcpy(ps, t->name, strlen(t->name) < 8 ? strlen(t->name) : 8);
        rds_push(t->pi, (uint16_t)(bbase | seg), 0,
                 (uint16_t)((uint8_t)ps[seg * 2] << 8 | (uint8_t)ps[seg * 2 + 1]));
        return;
    }
    int seg = (i / 2) % segs;
    uint8_t ch[4];
    for (int k = 0; k < 4; k++) {
        int p = seg * 4 + k;
        ch[k] = p < tl ? (uint8_t)t->text[p] : p == tl ? 0x0D : ' ';
    }
    rds_push(t->pi, (uint16_t)(0x2000 | bbase | seg), (uint16_t)(ch[0] << 8 | ch[1]),
             (uint16_t)(ch[2] << 8 | ch[3]));
}

static void rds_catch_up(void)
{
    uint64_t now = hal_time_ms();
    const station_t *t = f.func == 0 && !f.stc_at ? station_at(f.freq) : NULL;
    bool on = (prop_get(0x1502, 0) & 1) && t && t->name[0] && valid_station(t);
    if (!on) {
        f.rds_last_ms = now;
        return;
    }
    int due = (int)((now - f.rds_last_ms) * 114 / 10000);
    if (due > 0) {
        f.rds_last_ms += (uint64_t)due * 10000 / 114;
        for (int k = 0; k < due && k < FIFO + 5; k++) {
            rds_make(t);
        }
    }
}

/* ---- Commands ---- */

static void tune_to(uint32_t freq, int ms)
{
    f.freq = freq;
    f.stc = false;
    f.stc_at = hal_time_ms() + (uint64_t)ms;
    f.fifo_n = 0; /* the FIFO is cleared by a tune or seek (AN332, FM_RDS_STATUS) */
    f.rds_seq = 0;
    f.rds_last_ms = f.stc_at;
}

static void do_cmd(const uint8_t *tx, int n)
{
    f.err = false;
    f.nresp = 0;
    if (!f.up && tx[0] != 0x01) {
        f.cts_at = UINT64_MAX; /* powerdown: no answer */
        return;
    }
    uint64_t now = hal_time_ms();
    f.cts_at = now;
    switch (tx[0]) {
    case 0x01: /* POWER_UP */
        if (f.up || n < 3) {
            f.err = true;
            break;
        }
        f.func = tx[1] & 15;
        if (f.func > 1) {
            f.err = true;
            break;
        }
        f.up = true;
        f.nprops = 0;
        f.freq = f.func == 0 ? 8750 : 520;
        f.cts_at = now + 110; /* Table 31 */
        break;
    case 0x10: { /* GET_REV: an Si4735-D60 */
        static const uint8_t r[8] = {0x23, '6', '0', 0, 0, '6', '0', 'D'};
        set_resp(r, 8);
        break;
    }
    case 0x11: /* POWER_DOWN */
        f.up = false;
        f.stc_at = 0;
        break;
    case 0x12: /* SET_PROPERTY */
        if (n < 6) {
            f.err = true;
            break;
        }
        {
            uint16_t key = (uint16_t)(tx[2] << 8 | tx[3]), v = (uint16_t)(tx[4] << 8 | tx[5]);
            prop_set(key, v);
            if (key == 0x4000) {
                s_volume = v & 63;
            } else if (key == 0x4001) {
                s_muted = v != 0;
            }
        }
        break;
    case 0x13: { /* GET_PROPERTY */
        uint16_t v = prop_get((uint16_t)(tx[2] << 8 | tx[3]), 0);
        uint8_t r[3] = {0, (uint8_t)(v >> 8), (uint8_t)v};
        set_resp(r, 3);
        break;
    }
    case 0x14: /* GET_INT_STATUS */
        if (f.stc_at && now >= f.stc_at) {
            f.stc = true;
            f.stc_at = 0;
        }
        break;
    case 0x20:   /* FM_TUNE_FREQ */
    case 0x40: { /* AM_TUNE_FREQ */
        bool fm = tx[0] == 0x20;
        if (fm != (f.func == 0) || n < (fm ? 5 : 6)) {
            f.err = true;
            break;
        }
        uint32_t fr = (uint32_t)(tx[2] << 8 | tx[3]);
        if (fm ? (fr < 6400 || fr > 10800) : (fr < 149 || fr > 23000)) {
            f.err = true;
            break;
        }
        f.bltf = false;
        tune_to(fr, fm ? 60 : 80);
        break;
    }
    case 0x21:   /* FM_SEEK_START */
    case 0x41: { /* AM_SEEK_START */
        bool fm = tx[0] == 0x21;
        if (fm != (f.func == 0)) {
            f.err = true;
            break;
        }
        bool up = (tx[1] & 0x08) != 0, wrap = (tx[1] & 0x04) != 0;
        uint32_t lo = band_lo(), hi = band_hi(), sp = band_step();
        uint32_t fr = f.freq, start = f.freq;
        int channels = 0;
        f.bltf = false;
        for (;;) {
            channels++;
            if (up) {
                fr = fr + sp > hi ? (wrap ? lo : hi) : fr + sp;
            } else {
                fr = fr < lo + sp ? (wrap ? hi : lo) : fr - sp;
            }
            if (valid_station(station_at(fr))) {
                break;
            }
            if (fr == start || (!wrap && (fr == lo || fr == hi)) || channels > 4000) {
                f.bltf = true;
                break;
            }
        }
        int per = fm ? 60 : 80;
        int ms = channels * per;
        tune_to(fr, ms > 3000 ? 3000 : ms);
        break;
    }
    case 0x22:   /* FM_TUNE_STATUS */
    case 0x42: { /* AM_TUNE_STATUS */
        const station_t *t = station_at(f.freq);
        bool v = valid_station(t);
        uint8_t r[7] = {(uint8_t)((f.bltf ? 0x80 : 0) | (v ? 1 : 0)),
                        (uint8_t)(f.freq >> 8),
                        (uint8_t)f.freq,
                        (uint8_t)(t ? t->rssi : 6),
                        (uint8_t)(t ? t->rssi / 3 : 0),
                        0,
                        0};
        set_resp(r, 7);
        if (tx[1] & 2) { /* CANCEL */
            f.stc_at = 0;
            f.stc = true;
        }
        if (tx[1] & 1) {
            f.stc = false;
        }
        break;
    }
    case 0x23:   /* FM_RSQ_STATUS */
    case 0x43: { /* AM_RSQ_STATUS */
        const station_t *t = f.stc_at ? NULL : station_at(f.freq);
        bool v = valid_station(t);
        int rssi = t ? t->rssi : 6;
        bool stereo = tx[0] == 0x23 && v && rssi >= 40;
        uint8_t r[7] = {0,
                        (uint8_t)(v ? 1 : (rssi < 10 ? 8 : 0)),
                        (uint8_t)(stereo ? 0x80 | 100 : 0),
                        (uint8_t)rssi,
                        (uint8_t)(t ? rssi / 3 : 0),
                        0,
                        0};
        set_resp(r, tx[0] == 0x23 ? 7 : 5);
        break;
    }
    case 0x24: { /* FM_RDS_STATUS */
        if (f.func != 0) {
            f.err = true;
            break;
        }
        rds_catch_up();
        uint8_t r[12] = {0};
        const station_t *t = station_at(f.freq);
        r[1] = (uint8_t)((t && t->name[0] && !f.stc_at) ? 1 : 0);
        r[2] = (uint8_t)f.fifo_n;
        if (f.fifo_n) {
            for (int i = 0; i < 4; i++) {
                r[3 + 2 * i] = (uint8_t)(f.fifo[0][i] >> 8);
                r[4 + 2 * i] = (uint8_t)f.fifo[0][i];
            }
            if (!(tx[1] & 4)) {
                memmove(f.fifo[0], f.fifo[1], sizeof(f.fifo[0]) * (FIFO - 1));
                f.fifo_n--;
            }
        }
        if (tx[1] & 2) {
            f.fifo_n = 0;
        }
        set_resp(r, 12);
        break;
    }
    case 0x80:
    case 0x81:
        break;
    default:
        f.err = true;
        break;
    }
}

int sim_radio_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!f.plugged || addr != SIM_RADIO_ADDR) {
        return -1;
    }
    if (ntx > 0) {
        do_cmd(tx, ntx);
    }
    if (nrx > 0) {
        memset(rx, 0, (size_t)nrx);
        uint64_t now = hal_time_ms();
        if (now >= f.cts_at) {
            if (f.up && f.func == 0) {
                rds_catch_up();
            }
            uint8_t st = 0x80;
            st |= f.err ? 0x40 : 0;
            st |= f.stc ? 0x01 : 0;
            st |= (f.up && f.func == 0 && f.fifo_n) ? 0x04 : 0;
            rx[0] = st;
            for (int i = 1; i < nrx && i <= f.nresp; i++) {
                rx[i] = f.resp[i];
            }
        }
    }
    return 0;
}
