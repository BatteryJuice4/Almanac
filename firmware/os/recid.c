#include "os/recid.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"

/* 2024-01-01 00:00 UTC: anything earlier means the clock was never set. */
#define CLOCK_SET_AFTER 1704067200LL

static void format_uuid(uint8_t *b, char *out, size_t cap)
{
    b[6] = (uint8_t)((b[6] & 0x0f) | 0x40); /* version 4 */
    b[8] = (uint8_t)((b[8] & 0x3f) | 0x80); /* RFC 9562 variant */
    snprintf(out, cap, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0],
             b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13],
             b[14], b[15]);
}

void recid_new(char *out, size_t cap)
{
    uint8_t b[16];
    for (int i = 0; i < 16; i += 4) {
        uint32_t r = hal_random();
        memcpy(&b[i], &r, 4);
    }
    format_uuid(b, out, cap);
}

/* MurmurHash3's finaliser: a bijection on 32-bit words. */
static uint32_t mix(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}

void recid_from_seed(const uint32_t seed[4], uint32_t n, char *out, size_t cap)
{
    /* Word 0 is a bijection of n (so IDs differ); the version and variant bits are in
     * words 1 and 2. */
    uint32_t w[4];
    w[0] = mix(seed[0] ^ n);
    for (int i = 1; i < 4; i++) {
        w[i] = mix(seed[i] ^ mix(n + 0x9e3779b9u * (uint32_t)i));
    }
    uint8_t b[16];
    for (int i = 0; i < 4; i++) {
        b[4 * i] = (uint8_t)(w[i] >> 24);
        b[4 * i + 1] = (uint8_t)(w[i] >> 16);
        b[4 * i + 2] = (uint8_t)(w[i] >> 8);
        b[4 * i + 3] = (uint8_t)w[i];
    }
    format_uuid(b, out, cap);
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
