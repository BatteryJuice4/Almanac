/*
 * nmea.c — NMEA 0183 sentences (nmea.h, docs/gps.md).
 */
#include "os/nmea.h"

#include <string.h>

#include "os/dt.h"

#define FIELDS_MAX 24

void nmea_init(nmea_t *m)
{
    memset(m, 0, sizeof(*m));
}

uint8_t nmea_checksum(const char *body, int len)
{
    uint8_t x = 0;
    for (int i = 0; i < len; i++) {
        x ^= (uint8_t)body[i];
    }
    return x;
}

static int hexval(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}

/* A decimal number ("-12.345"); false if the field is empty or not a number. */
static bool num(const char *s, double *out)
{
    bool neg = *s == '-';
    if (*s == '-' || *s == '+') {
        s++;
    }
    double v = 0, scale = 1;
    int digits = 0;
    bool dot = false;
    for (; *s; s++) {
        if (*s == '.' && !dot) {
            dot = true;
        } else if (*s >= '0' && *s <= '9' && digits < 15) {
            if (dot) {
                scale /= 10;
                v += (*s - '0') * scale;
            } else {
                v = v * 10 + (*s - '0');
            }
            digits++;
        } else {
            return false;
        }
    }
    if (!digits) {
        return false;
    }
    *out = neg ? -v : v;
    return true;
}

static bool inum(const char *s, int lo, int hi, int *out)
{
    double v;
    if (!num(s, &v) || v != (double)(int)v || v < lo || v > hi) {
        return false;
    }
    *out = (int)v;
    return true;
}

/* "ddmm.mmmm" + hemisphere into degrees (max: 90 or 180). */
static bool coord(const char *v, const char *hemi, int max, double *out)
{
    double x;
    if (!num(v, &x) || x < 0 || hemi[1] != '\0') {
        return false;
    }
    int deg = (int)(x / 100);
    double min = x - deg * 100.0;
    if (min >= 60.0 || deg > max) {
        return false;
    }
    double d = deg + min / 60.0;
    if (d > max) {
        return false;
    }
    char h = hemi[0];
    bool neg = h == (max == 90 ? 'S' : 'W');
    if (h != (max == 90 ? 'N' : 'E') && !neg) {
        return false;
    }
    *out = neg ? -d : d;
    return true;
}

static int talker_sys(const char *f0)
{
    if (!strncmp(f0, "GP", 2)) {
        return NMEA_SYS_GPS;
    }
    if (!strncmp(f0, "GL", 2)) {
        return NMEA_SYS_GLONASS;
    }
    if (!strncmp(f0, "GA", 2)) {
        return NMEA_SYS_GALILEO;
    }
    if (!strncmp(f0, "GB", 2) || !strncmp(f0, "BD", 2)) {
        return NMEA_SYS_BEIDOU;
    }
    if (!strncmp(f0, "GQ", 2)) {
        return NMEA_SYS_QZSS;
    }
    return 0; /* GN: combined */
}

static bool is_used(const nmea_t *m, int sys, int prn)
{
    for (int i = 0; i < m->nused; i++) {
        if (m->used[i].prn == prn && m->used[i].sys == sys) {
            return true;
        }
    }
    return false;
}

static void mark_used(nmea_t *m)
{
    for (int i = 0; i < m->nsats; i++) {
        m->sats[i].used = is_used(m, m->sats[i].sys, m->sats[i].prn);
    }
}

/* hhmmss(.sss) and ddmmyy into seconds since 1970. */
static bool rmc_time(const char *t, const char *d, int64_t *utc, uint16_t *ms)
{
    if (strlen(t) < 6 || strlen(d) != 6) {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        if (t[i] < '0' || t[i] > '9' || d[i] < '0' || d[i] > '9') {
            return false;
        }
    }
    int hh = (t[0] - '0') * 10 + t[1] - '0', mi = (t[2] - '0') * 10 + t[3] - '0',
        ss = (t[4] - '0') * 10 + t[5] - '0';
    int dd = (d[0] - '0') * 10 + d[1] - '0', mo = (d[2] - '0') * 10 + d[3] - '0',
        yy = (d[4] - '0') * 10 + d[5] - '0';
    if (hh > 23 || mi > 59 || ss > 60 || dd < 1 || dd > 31 || mo < 1 || mo > 12) {
        return false;
    }
    double frac = 0;
    if (t[6] == '.' && !num(t + 6, &frac)) {
        return false;
    }
    int year = yy < 80 ? 2000 + yy : 1900 + yy;
    *utc = (int64_t)dt_days_from_civil(year, mo, dd) * 86400 + hh * 3600 + mi * 60 + ss;
    *ms = (uint16_t)(frac * 1000.0 + 0.5) % 1000;
    return true;
}

static int rmc(nmea_t *m, char **f, int n)
{
    if (n < 10) {
        return -1;
    }
    nmea_fix_t *x = &m->fix;
    int64_t utc;
    uint16_t ms;
    if (rmc_time(f[1], f[9], &utc, &ms)) {
        x->has_time = true;
        x->utc = utc;
        x->utc_ms = ms;
    } else if (f[1][0] && f[9][0]) {
        return -1; /* a time or date that cannot be: the rest isn't trusted either */
    }
    bool ok = f[2][0] == 'A' && !(n > 12 && f[12][0] == 'N');
    double lat, lon, kn, course;
    if (ok && coord(f[3], f[4], 90, &lat) && coord(f[5], f[6], 180, &lon)) {
        x->valid = true;
        x->lat = lat;
        x->lon = lon;
        x->speed_mps = num(f[7], &kn) && kn >= 0 ? (float)(kn * 0.514444) : 0.0f;
        x->has_course = num(f[8], &course) && course >= 0 && course < 360.5;
        x->course_deg = x->has_course ? (float)course : 0.0f;
    } else {
        x->valid = false;
        x->fix = 0;
    }
    return NMEA_RMC;
}

static int gga(nmea_t *m, char **f, int n)
{
    if (n < 10) {
        return -1;
    }
    nmea_fix_t *x = &m->fix;
    int q, sats;
    double hdop, alt;
    if (!inum(f[6], 0, 9, &q)) {
        return -1;
    }
    x->sats_used = inum(f[7], 0, 99, &sats) ? sats : 0;
    if (num(f[8], &hdop) && hdop > 0 && hdop < 100) {
        x->hdop = (float)hdop;
    }
    x->has_alt = q > 0 && num(f[9], &alt) && alt > -1000 && alt < 100000;
    x->alt_m = x->has_alt ? (float)alt : 0.0f;
    if (q == 0) {
        x->fix = 0;
    } else if (x->fix < 2) {
        x->fix = x->has_alt ? 3 : 2; /* until a GSA says */
    }
    return NMEA_GGA;
}

static int gsa(nmea_t *m, char **f, int n, bool first)
{
    if (n < 18) {
        return -1;
    }
    int fix, sys = talker_sys(f[0]), id;
    if (!inum(f[2], 1, 3, &fix)) {
        return -1;
    }
    if (n > 18 && inum(f[18], 1, 15, &id)) {
        sys = id;
    }
    if (!sys) {
        sys = NMEA_SYS_GPS;
    }
    if (first) {
        m->nused = 0; /* a new epoch's GSA list */
    }
    for (int i = 3; i <= 14; i++) {
        int prn;
        if (inum(f[i], 1, 999, &prn) && m->nused < NMEA_USED_MAX && !is_used(m, sys, prn)) {
            m->used[m->nused].sys = (uint8_t)sys;
            m->used[m->nused].prn = (uint16_t)prn;
            m->nused++;
        }
    }
    m->fix.fix = fix == 1 ? 0 : (uint8_t)fix;
    double hdop;
    if (num(f[16], &hdop) && hdop > 0 && hdop < 100) {
        m->fix.hdop = (float)hdop;
    }
    mark_used(m);
    return NMEA_GSA;
}

static int gsv(nmea_t *m, char **f, int n)
{
    int total, msg, inview;
    if (n < 4 || !inum(f[1], 1, 9, &total) || !inum(f[2], 1, total, &msg) ||
        !inum(f[3], 0, 99, &inview)) {
        return -1;
    }
    int sys = talker_sys(f[0]);
    if (!sys) {
        sys = NMEA_SYS_GPS;
    }
    if (msg == 1) { /* this system's list starts again */
        int k = 0;
        for (int i = 0; i < m->nsats; i++) {
            if (m->sats[i].sys != sys) {
                m->sats[k++] = m->sats[i];
            }
        }
        m->nsats = k;
    }
    int groups = (n - 4) / 4; /* a trailing signal id (NMEA 4.10) is ignored */
    for (int g = 0; g < groups; g++) {
        char **s = f + 4 + g * 4;
        int prn, e, a, snr;
        if (!inum(s[0], 1, 999, &prn)) {
            continue;
        }
        nmea_sat_t v = {.sys = (uint8_t)sys, .prn = (uint16_t)prn, .elev = -1, .az = -1, .snr = -1};
        if (inum(s[1], -90, 90, &e)) {
            v.elev = (int8_t)e;
        }
        if (inum(s[2], 0, 359, &a)) {
            v.az = (int16_t)a;
        }
        if (inum(s[3], 0, 99, &snr)) {
            v.snr = (int8_t)snr;
        }
        v.used = is_used(m, sys, prn);
        int i = 0;
        while (i < m->nsats && !(m->sats[i].sys == sys && m->sats[i].prn == prn)) {
            i++;
        }
        if (i < m->nsats) {
            if (v.snr > m->sats[i].snr) {
                m->sats[i] = v; /* another signal of the same satellite */
            }
        } else if (m->nsats < NMEA_SATS_MAX) {
            m->sats[m->nsats++] = v;
        }
    }
    return msg == total ? NMEA_GSV : 0;
}

unsigned nmea_line(nmea_t *m, const char *line)
{
    static char buf[NMEA_LINE_MAX + 1]; /* one parser at a time (the UI task) */
    int len = (int)strlen(line);
    if (len < 9 || len > NMEA_LINE_MAX || line[0] != '$' || line[len - 3] != '*') {
        m->bad++;
        return 0;
    }
    int hi = hexval(line[len - 2]), lo = hexval(line[len - 1]);
    if (hi < 0 || lo < 0 || nmea_checksum(line + 1, len - 4) != (uint8_t)(hi << 4 | lo)) {
        m->bad++;
        return 0;
    }
    memcpy(buf, line + 1, (size_t)(len - 4));
    buf[len - 4] = '\0';
    char *f[FIELDS_MAX];
    int n = 0;
    char *p = buf;
    f[n++] = p;
    for (; *p; p++) {
        if (*p == ',') {
            *p = '\0';
            if (n == FIELDS_MAX) {
                m->bad++;
                return 0;
            }
            f[n++] = p + 1;
        } else if ((unsigned char)*p < 0x20 || (unsigned char)*p > 0x7E) {
            m->bad++;
            return 0;
        }
    }
    if (strlen(f[0]) != 5) {
        m->bad++;
        return 0;
    }
    const char *type = f[0] + 2;
    bool first_gsa = strcmp(m->prev, "GSA") != 0;
    memcpy(m->prev, type, 4);
    int got = !strcmp(type, "RMC")   ? rmc(m, f, n)
              : !strcmp(type, "GGA") ? gga(m, f, n)
              : !strcmp(type, "GSA") ? gsa(m, f, n, first_gsa)
              : !strcmp(type, "GSV") ? gsv(m, f, n)
                                     : 0; /* a sentence we don't need */
    if (got < 0) {
        m->bad++;
        return 0;
    }
    m->good++;
    return (unsigned)got;
}

unsigned nmea_feed(nmea_t *m, const uint8_t *data, int len)
{
    unsigned got = 0;
    for (int i = 0; i < len; i++) {
        char c = (char)data[i];
        if (c == '$') {
            m->n = 0; /* a sentence starts here, whatever came before */
        }
        if (c == '\r' || c == '\n') {
            if (m->n > 0) {
                m->line[m->n] = '\0';
                got |= nmea_line(m, m->line);
            }
            m->n = 0;
            continue;
        }
        if (m->n < 0) {
            continue; /* skipping a line that was too long */
        }
        if (m->n == 0 && c != '$') {
            continue; /* noise between sentences */
        }
        if (m->n >= NMEA_LINE_MAX) {
            m->bad++;
            m->n = -1;
            continue;
        }
        m->line[m->n++] = c;
    }
    return got;
}
