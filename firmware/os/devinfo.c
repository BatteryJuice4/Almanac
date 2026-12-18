/*
 * devinfo.c — see devinfo.h. Format (all keys always there; -1 or "" when not known):
 *
 *   {"format": 1, "time": UTC seconds, "name": "...", "os": "...", "api": revision,
 *    "battery": {"percent": n, "mv": n, "source": "battery|usb|pad", "charging": bool,
 *                "full": bool, "hours_left": n},
 *    "card": {"total_kb": n, "free_kb": n}, "flash": {"total_kb": n, "free_kb": n},
 *    "apps": [{"id": "...", "name": "...", "version": "...", "native": bool}, ...],
 *    "power": [[time, kind, percent], ...]}
 *
 * kind is pda.h's PDA_PWR_* (os/powerlog.h), oldest first.
 */
#include "os/devinfo.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/battery.h"
#include "os/bt.h"
#include "os/os.h"
#include "os/pkg.h"
#include "os/powerlog.h"
#include "pda.h"

#ifndef PDA_VERSION /* given by the firmware's build */
#define PDA_VERSION "simulator"
#endif

typedef struct {
    char *p;
    int cap, n;
    bool full;
} out_t;

static void put(out_t *o, const char *s, int len)
{
    if (o->full || o->n + len >= o->cap) {
        o->full = true;
        return;
    }
    memcpy(o->p + o->n, s, (size_t)len);
    o->n += len;
    o->p[o->n] = '\0';
}

static void puts_(out_t *o, const char *s)
{
    put(o, s, (int)strlen(s));
}

static void putf(out_t *o, const char *fmt, long long a)
{
    char t[32];
    put(o, t, snprintf(t, sizeof(t), fmt, a));
}

/* A JSON string: quotes, backslashes and control characters escaped; UTF-8 kept. */
static void put_str(out_t *o, const char *s)
{
    puts_(o, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            char e[2] = {'\\', (char)c};
            put(o, e, 2);
        } else if (c < 0x20) {
            putf(o, "\\u%04llx", c);
        } else {
            put(o, (const char *)&c, 1);
        }
    }
    puts_(o, "\"");
}

static void space(out_t *o, const char *key, const char *volume)
{
    uint32_t total = 0, left = 0;
    bool ok = hal_fs_mounted(volume) && hal_fs_space(volume, &total, &left) >= 0;
    puts_(o, ", \"");
    puts_(o, key);
    putf(o, "\": {\"total_kb\": %lld", ok ? (long long)total : -1);
    putf(o, ", \"free_kb\": %lld}", ok ? (long long)left : -1);
}

int devinfo_build(char *buf, int cap)
{
    out_t o = {buf, cap - 4, 0, false}; /* room kept for "]}\n" */
    if (cap < 64) {
        return -1;
    }
    buf[0] = '\0';
    putf(&o, "{\"format\": %lld", DEVINFO_VERSION);
    putf(&o, ", \"time\": %lld, \"name\": ", (long long)hal_rtc_get());
    put_str(&o, bt_name());
    puts_(&o, ", \"os\": ");
    put_str(&o, PDA_VERSION);
    putf(&o, ", \"api\": %lld", PDA_API_REVISION);

    unsigned pwr = hal_power_source();
    int pct = battery_percent(), mv = hal_battery_mv();
    putf(&o, ", \"battery\": {\"percent\": %lld", pct);
    putf(&o, ", \"mv\": %lld, \"source\": ", mv > 0 ? mv : -1);
    put_str(&o, pwr & HAL_PWR_USB ? "usb" : pwr & HAL_PWR_WIRELESS ? "pad" : "battery");
    puts_(&o, pwr & HAL_PWR_CHARGING ? ", \"charging\": true" : ", \"charging\": false");
    puts_(&o, pwr & HAL_PWR_FULL ? ", \"full\": true" : ", \"full\": false");

    /* The power history (and the hours left from it) from the app heap, given back at once. */
    size_t mark = os_app_heap_mark();
    powerlog_rec_t *r = os_app_alloc_raw(POWERLOG_MAX * sizeof(*r));
    int n = r ? powerlog_read(r, POWERLOG_MAX) : 0;
    if (n < 0) {
        n = 0;
    }
    putf(&o, ", \"hours_left\": %lld}", n && pct >= 0 ? powerlog_hours_left(r, n, pct) : -1);
    space(&o, "card", "/sd");
    space(&o, "flash", "/flash");

    puts_(&o, ", \"apps\": [");
    for (int i = 0; i < pkg_count(); i++) {
        const pkg_t *p = pkg_get(i);
        puts_(&o, i ? ", {\"id\": " : "{\"id\": ");
        put_str(&o, p->info.id);
        puts_(&o, ", \"name\": ");
        put_str(&o, p->info.name);
        puts_(&o, ", \"version\": ");
        put_str(&o, p->info.version);
        puts_(&o, p->info.native[0] ? ", \"native\": true}" : ", \"native\": false}");
    }
    puts_(&o, "], \"power\": [");
    if (o.full) {
        os_app_heap_release(mark);
        return -1;
    }
    /* The newest records of the last DEVINFO_DAYS that fit: about 22 bytes each. */
    int64_t since = hal_rtc_get() - (int64_t)DEVINFO_DAYS * 86400;
    int first = 0;
    while (first < n && (int64_t)r[first].time < since) {
        first++;
    }
    int fit = (o.cap - o.n) / 24;
    if (n - first > fit) {
        first = n - (fit > 0 ? fit : 0);
    }
    char t[48];
    for (int i = first; i < n && !o.full; i++) {
        int len = snprintf(t, sizeof(t), "%s[%lu, %d, %d]", i > first ? ", " : "", (unsigned long)r[i].time,
                           r[i].kind, r[i].percent);
        if (o.n + len >= o.cap) {
            break; /* stops at a whole record */
        }
        put(&o, t, len);
    }
    os_app_heap_release(mark);
    memcpy(buf + o.n, "]}\n", 4); /* the room kept above */
    return o.n + 3;
}

bool devinfo_save(void)
{
    if (!hal_fs_mounted("/sd")) {
        return false;
    }
    size_t mark = os_app_heap_mark();
    int cap = 24 * 1024;
    char *buf = os_app_alloc_raw((size_t)cap);
    int n = buf ? devinfo_build(buf, cap) : -1;
    bool ok = false;
    if (n > 0) {
        int fd = hal_fs_open(DEVINFO_FILE, HAL_FS_WRITE);
        if (fd >= 0) {
            ok = hal_fs_write(fd, buf, n) == n;
            ok = hal_fs_close(fd) >= 0 && ok;
        }
    }
    os_app_heap_release(mark);
    return ok;
}
