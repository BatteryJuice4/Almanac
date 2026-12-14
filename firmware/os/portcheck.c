#include "os/portcheck.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/battery.h"
#include "os/exp.h"

typedef struct {
    void (*fn)(void *, const portcheck_line_t *);
    void *ctx;
    portcheck_sum_t *sum;
} run_t;

const char *portcheck_verdict(portcheck_verdict_t v)
{
    return v == PORTCHECK_OK ? "ok" : v == PORTCHECK_ABSENT ? "-" : "FAILED";
}

__attribute__((format(printf, 4, 5))) static void line(const run_t *r, const char *what,
                                                       portcheck_verdict_t v, const char *fmt, ...)
{
    char detail[80];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);
    portcheck_line_t l = {what, v, detail};
    *(v == PORTCHECK_OK       ? &r->sum->ok
      : v == PORTCHECK_ABSENT ? &r->sum->absent
                              : &r->sum->failed) += 1;
    r->fn(r->ctx, &l);
}

/* ---- Time ------------------------------------------------------------------------------- */

static void check_time(const run_t *r)
{
    uint64_t t0 = hal_time_ms();
    for (int i = 0; i < 10; i++) {
        hal_delay_us(2000);
    }
    unsigned took = (unsigned)(hal_time_ms() - t0);
    /* Never shorter; twice as long is fine, the tick may be coarse. */
    line(r, "time", took >= 19 && took <= 60 ? PORTCHECK_OK : PORTCHECK_FAILED,
         "10 waits of 2 ms took %u ms", took);

    /* From one second's change to the next, against hal_time_ms(). */
    uint64_t start = hal_time_ms(), first = 0;
    int64_t was = hal_rtc_get(), now = was;
    /* Counted too, in case it is hal_time_ms() that stands still. */
    for (int i = 0; i < 1000 && hal_time_ms() - start < 2500; i++) {
        hal_delay_us(5000);
        now = hal_rtc_get();
        if (now != was) {
            if (first || now != was + 1) {
                break;
            }
            first = hal_time_ms();
            was = now;
        }
    }
    took = first ? (unsigned)(hal_time_ms() - first) : 0;
    bool ok = first && now == was + 1 && took >= 950 && took <= 1050;
    if (!first) {
        line(r, "clock", PORTCHECK_FAILED, "it stands still");
    } else {
        line(r, "clock", ok ? PORTCHECK_OK : PORTCHECK_FAILED, "a second took %u ms", took);
    }
}

static void check_random(const run_t *r)
{
    uint32_t v[16], all0 = 0, all1 = ~0u;
    bool same = false;
    for (int i = 0; i < 16; i++) {
        v[i] = hal_random();
        all0 |= v[i];
        all1 &= v[i];
        for (int j = 0; j < i; j++) {
            same = same || v[i] == v[j];
        }
    }
    /* 16 fair numbers: a stuck bit has a chance of 1 in 1,000; two alike, 1 in 35 million. */
    int stuck = __builtin_popcount(~all0) + __builtin_popcount(all1);
    if (same || stuck > 2) {
        line(r, "random", PORTCHECK_FAILED, "%s", same ? "numbers repeat" : "bits are stuck");
    } else {
        line(r, "random", PORTCHECK_OK, "looks random");
    }
}

/* ---- Memory ----------------------------------------------------------------------------- */

static void check_memory(const run_t *r)
{
    static const struct {
        const char *name;
        void *(*get)(size_t *);
    } areas[] = {
        {"apps", hal_app_heap},       {"Lua", hal_lua_arena},       {"packages", hal_pkg_area},
        {"index", hal_index_cache},   {"words", hal_words_area}, {"kanji", hal_kanji_area},    {"controls", hal_ctl_area},
        {"clipboard", hal_clip_area}, {"screen", hal_ui_save_area},
    };
    size_t total = 0;
    for (unsigned i = 0; i < sizeof(areas) / sizeof(areas[0]); i++) {
        size_t n = 0;
        uint8_t *p = areas[i].get(&n);
        if (!p || !n) {
            line(r, "memory", PORTCHECK_FAILED, "none for %s", areas[i].name);
            return;
        }
        if ((uintptr_t)p % 8) {
            line(r, "memory", PORTCHECK_FAILED, "%s: not on 8 bytes", areas[i].name);
            return;
        }
        /* The last word, put back at once: the OS is using these. */
        volatile uint32_t *w = (volatile uint32_t *)(void *)(p + (n & ~(size_t)7) - 4);
        uint32_t st = hal_critical_enter();
        uint32_t keep = *w;
        *w = ~keep;
        bool ok = *w == ~keep;
        *w = keep;
        ok = ok && *w == keep;
        hal_critical_exit(st);
        if (!ok) {
            line(r, "memory", PORTCHECK_FAILED, "%s: it doesn't keep what is written",
                 areas[i].name);
            return;
        }
        total += n;
    }
    line(r, "memory", PORTCHECK_OK, "%u KB in %u areas", (unsigned)(total / 1024),
         (unsigned)(sizeof(areas) / sizeof(areas[0])));
}

/* ---- Files ------------------------------------------------------------------------------ */

#define FILE_BYTES 9000 /* more than a flash sector and a card's block, and not a multiple */

static uint8_t pattern(int i)
{
    return (uint8_t)(i * 7 + (i >> 8));
}

static bool put(const char *path, unsigned mode, int from, int n)
{
    uint8_t buf[250];
    int fd = hal_fs_open(path, mode);
    for (int at = 0; fd >= 0 && at < n; at += (int)sizeof(buf)) {
        int part = n - at < (int)sizeof(buf) ? n - at : (int)sizeof(buf);
        for (int i = 0; i < part; i++) {
            buf[i] = pattern(from + at + i);
        }
        if (hal_fs_write(fd, buf, part) != part) {
            hal_fs_close(fd);
            return false;
        }
    }
    return fd >= 0 && hal_fs_close(fd) >= 0;
}

/* The whole file is the pattern, but for byte `odd`, which is 0xA5 (-1: none). */
static bool same(const char *path, int size, int odd)
{
    uint8_t buf[250];
    int fd = hal_fs_open(path, HAL_FS_READ), at = 0, n = 0;
    while (fd >= 0 && (n = hal_fs_read(fd, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++, at++) {
            if (buf[i] != (at == odd ? 0xA5 : pattern(at))) {
                hal_fs_close(fd);
                return false;
            }
        }
    }
    if (fd >= 0) {
        hal_fs_close(fd);
    }
    return fd >= 0 && n == 0 && at == size;
}

static bool listed(const char *dir, const char *name, uint32_t size)
{
    hal_fs_entry_t e;
    bool found = false;
    int dh = hal_fs_dir_open(dir);
    while (dh >= 0 && hal_fs_dir_read(dh, &e) == 1) {
        found = found || (!strcmp(e.name, name) && !e.is_dir && e.size == size);
    }
    if (dh >= 0) {
        hal_fs_dir_close(dh);
    }
    return found;
}

/* What failed, or NULL. */
static const char *try_files(const char *dir, const char *a, const char *b)
{
    hal_fs_entry_t e;
    const uint8_t odd = 0xA5;
    uint8_t got = 0;
    if (hal_fs_mkdir(dir) < 0) {
        return "making a folder";
    }
    if (hal_fs_mkdir(dir) != HAL_FS_EEXIST) {
        return "a folder made twice";
    }
    if (hal_fs_stat(a, &e) != HAL_FS_ENOENT || hal_fs_open(a, HAL_FS_READ) != HAL_FS_ENOENT) {
        return "a file that isn't there";
    }
    if (!put(a, HAL_FS_WRITE, 0, FILE_BYTES - 1000)) {
        return "writing";
    }
    if (!put(a, HAL_FS_WRITE | HAL_FS_APPEND, FILE_BYTES - 1000, 1000) ||
        !same(a, FILE_BYTES, -1)) {
        return "adding to a file";
    }
    int fd = hal_fs_open(a, HAL_FS_WRITE | HAL_FS_UPDATE);
    bool ok = fd >= 0 && hal_fs_seek(fd, 5000) == 5000 && hal_fs_write(fd, &odd, 1) == 1;
    ok = fd >= 0 && hal_fs_close(fd) >= 0 && ok;
    if (!ok || !same(a, FILE_BYTES, 5000)) {
        return "changing in place";
    }
    fd = hal_fs_open(a, HAL_FS_READ);
    ok = fd >= 0 && hal_fs_seek(fd, 5000) == 5000 && hal_fs_read(fd, &got, 1) == 1 && got == odd;
    if (fd >= 0) {
        hal_fs_close(fd);
    }
    if (!ok) {
        return "moving within a file";
    }
    if (!put(b, HAL_FS_WRITE, 0, 10) || hal_fs_rename(a, b) < 0 ||
        hal_fs_stat(a, &e) != HAL_FS_ENOENT || !same(b, FILE_BYTES, 5000)) {
        return "a rename over another file";
    }
    if (hal_fs_truncate(b, 4000) < 0 || !same(b, 4000, -1)) {
        return "cutting a file";
    }
    if (!listed(dir, strrchr(b, '/') + 1, 4000)) {
        return "listing a folder";
    }
    uint32_t total = 0, left = 0;
    char vol[8];
    snprintf(vol, sizeof(vol), "%.*s", (int)(strchr(dir + 1, '/') - dir), dir);
    if (hal_fs_space(vol, &total, &left) < 0 || total == 0 || left > total) {
        return "the free space";
    }
    if (hal_fs_remove(b) < 0 || hal_fs_remove(dir) < 0 || hal_fs_stat(dir, &e) != HAL_FS_ENOENT) {
        return "removing";
    }
    return NULL;
}

static void check_files(const run_t *r, const char *volume, bool required)
{
    if (!hal_fs_mounted(volume)) {
        line(r, volume, required ? PORTCHECK_FAILED : PORTCHECK_ABSENT, "%s",
             required ? "not mounted" : "no card");
        return;
    }
    char dir[32], a[40], b[40];
    snprintf(dir, sizeof(dir), "%s/portchk.tmp", volume);
    snprintf(a, sizeof(a), "%s/a", dir);
    snprintf(b, sizeof(b), "%s/b", dir);
    hal_fs_remove(a); /* from a run that was cut short */
    hal_fs_remove(b);
    hal_fs_remove(dir);
    uint64_t t0 = hal_time_ms();
    const char *bad = try_files(dir, a, b);
    if (bad) {
        hal_fs_remove(a);
        hal_fs_remove(b);
        hal_fs_remove(dir);
        line(r, volume, PORTCHECK_FAILED, "%s", bad);
    } else {
        line(r, volume, PORTCHECK_OK, "files work (%u ms)", (unsigned)(hal_time_ms() - t0));
    }
}

/* ---- Parts ------------------------------------------------------------------------------ */

static void check_display(const run_t *r)
{
    const hal_lcd_info_t *i = hal_lcd_info();
    if (!i || !i->name || i->width < 160 || i->height < 160 || i->width > HAL_LCD_MAX_WIDTH ||
        i->height > HAL_LCD_MAX_HEIGHT || i->width % 2 || !i->pitch_um) {
        line(r, "display", PORTCHECK_FAILED, "hal_lcd_info() makes no sense");
        return;
    }
    line(r, "display", hal_lcd_present() ? PORTCHECK_OK : PORTCHECK_ABSENT, "%s, %d x %d%s",
         i->name, i->width, i->height, i->color ? ", color" : "");
}

static void check_battery(const run_t *r)
{
    int mv = hal_battery_mv();
    if (mv < 0) {
        line(r, "battery", PORTCHECK_ABSENT, "not measured");
    } else {
        line(r, "battery", mv >= 2500 && mv <= 4500 ? PORTCHECK_OK : PORTCHECK_FAILED,
             "%d mV, %d%%", mv, battery_percent());
    }
}

static void check_features(const run_t *r)
{
    static const struct {
        uint8_t feature;
        const char *name;
    } parts[] = {
        {PDA_FEAT_TOUCH, "touch"},  {PDA_FEAT_LIGHT, "light"},     {PDA_FEAT_WIFI, "Wi-Fi"},
        {PDA_FEAT_BLUETOOTH, "BT"}, {PDA_FEAT_REMOTE, "remote"},   {PDA_FEAT_IRBEAM, "IrDA"},
        {PDA_FEAT_NFC, "NFC"},      {PDA_FEAT_MODULES, "modules"}, {PDA_FEAT_CARD, "card"},
    };
    uint32_t f = hal_features();
    char list[80] = "";
    size_t n = 0;
    for (unsigned i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        if (f & HAL_FEAT(parts[i].feature) && n < sizeof(list)) {
            n += (size_t)snprintf(list + n, sizeof(list) - n, "%s%s", n ? ", " : "", parts[i].name);
        }
    }
    line(r, "features", PORTCHECK_OK, "%s", n ? list : "only what it must");
    for (int i = 0; i < hal_part_count(); i++) {
        const hal_part_t *p = hal_part(i);
        bool ok = p && p->name && p->features && (!(p->flags & EXP_FLAG_UART) || p->baud);
        line(r, "part", ok ? PORTCHECK_OK : PORTCHECK_FAILED, "%s", ok ? p->name : "no name?");
    }
}

void portcheck_run(void (*fn)(void *, const portcheck_line_t *), void *ctx, portcheck_sum_t *sum)
{
    run_t r = {fn, ctx, sum};
    *sum = (portcheck_sum_t){0};
    check_time(&r);
    check_random(&r);
    check_memory(&r);
    check_files(&r, "/flash", true);
    check_files(&r, "/sd", false);
    check_display(&r);
    check_battery(&r);
    check_features(&r);
}
