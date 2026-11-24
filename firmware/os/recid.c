#include "os/recid.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"

/* 2024-01-01 00:00 UTC: anything earlier means the clock was never set. */
#define CLOCK_SET_AFTER 1704067200LL

void recid_new(char *out, size_t cap)
{
    uint8_t b[16];
    for (int i = 0; i < 16; i += 4) {
        uint32_t r = hal_random();
        memcpy(&b[i], &r, 4);
    }
    b[6] = (uint8_t)((b[6] & 0x0f) | 0x40); /* version 4 */
    b[8] = (uint8_t)((b[8] & 0x3f) | 0x80); /* RFC 9562 variant */
    snprintf(out, cap, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0],
             b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13],
             b[14], b[15]);
}

int64_t recid_now(void)
{
    int64_t t = hal_rtc_get();
    return t >= CLOCK_SET_AFTER ? t : 0;
}

static bool format(int64_t utc, char *out, size_t cap, bool iso)
{
    if (utc <= 0) {
        if (cap) {
            out[0] = '\0';
        }
        return false;
    }
    dt_t t;
    dt_from_secs(utc, &t);
    snprintf(out, cap, iso ? "%04d-%02d-%02dT%02d:%02d:%02dZ" : "%04d%02d%02dT%02d%02d%02dZ",
             t.year, t.month, t.day, t.hour, t.min, t.sec);
    return true;
}

bool recid_format_basic(int64_t utc, char *out, size_t cap)
{
    return format(utc, out, cap, false);
}

bool recid_format_iso(int64_t utc, char *out, size_t cap)
{
    return format(utc, out, cap, true);
}

/* Reads exactly n digits. */
static bool digits(const char **p, int n, int *out)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        char c = (*p)[i];
        if (c < '0' || c > '9') {
            return false;
        }
        v = v * 10 + (c - '0');
    }
    *p += n;
    *out = v;
    return true;
}

static bool skip(const char **p, char c, bool extended)
{
    if (!extended) {
        return true;
    }
    if (**p != c) {
        return false;
    }
    (*p)++;
    return true;
}

int64_t recid_parse_time(const char *s)
{
    if (!s) {
        return 0;
    }
    const char *p = s;
    bool ext = strlen(s) > 4 && s[4] == '-';
    int y, mo, d, h, mi, se;
    if (!digits(&p, 4, &y) || !skip(&p, '-', ext) || !digits(&p, 2, &mo) || !skip(&p, '-', ext) ||
        !digits(&p, 2, &d) || *p++ != 'T' || !digits(&p, 2, &h) || !skip(&p, ':', ext) ||
        !digits(&p, 2, &mi) || !skip(&p, ':', ext) || !digits(&p, 2, &se) || *p++ != 'Z' || *p) {
        return 0;
    }
    if (mo < 1 || mo > 12 || d < 1 || d > dt_days_in_month(y, mo) || h > 23 || mi > 59 || se > 59) {
        return 0;
    }
    dt_t t = {0};
    t.year = (int16_t)y;
    t.month = (int8_t)mo;
    t.day = (int8_t)d;
    t.hour = (int8_t)h;
    t.min = (int8_t)mi;
    t.sec = (int8_t)se;
    return dt_to_secs(&t);
}
