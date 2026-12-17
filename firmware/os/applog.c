/*
 * applog.c — card apps' logs and crash reports on the card (applog.h).
 */
#include "os/applog.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/pkg.h"
#include "os/tz.h"
#include "pda.h"

#define TAG "applog"

#ifndef PDA_VERSION /* given by the firmware's build */
#define PDA_VERSION "simulator"
#endif

static char s_id[PKG_ID_MAX + 1]; /* the card app running, "" for none */
static char s_version[16];
static char s_ring[APPLOG_RING];  /* its log since it started (or the last flush) */
static int s_len;                 /* bytes in s_ring, oldest first */
static bool s_cut;                /* lines were dropped from the front */

static void path_of(const char *suffix, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%s%s", APPLOG_DIR, s_id, suffix);
}

/* "2026-12-16 10:00:05", local time. */
static void stamp(char *out, int cap)
{
    dt_t t;
    dt_from_secs(tz_local(hal_rtc_get()), &t);
    snprintf(out, (size_t)cap, "%04d-%02d-%02d %02d:%02d:%02d", t.year, t.month, t.day, t.hour,
             t.min, t.sec);
}

/* Room for n more bytes: the oldest whole lines go. */
static void make_room(int n)
{
    if (s_len + n <= APPLOG_RING) {
        return;
    }
    int drop = s_len + n - APPLOG_RING;
    while (drop < s_len && s_ring[drop - 1] != '\n') {
        drop++;
    }
    drop = drop > s_len ? s_len : drop;
    memmove(s_ring, s_ring + drop, (size_t)(s_len - drop));
    s_len -= drop;
    s_cut = true;
}

void applog_line(const char *msg)
{
    if (!s_id[0] || !msg) {
        return;
    }
    char when[24], line[APPLOG_RING / 2];
    stamp(when, sizeof(when));
    int n = snprintf(line, sizeof(line), "%s %s\n", when + 11, msg); /* the time of day */
    if (n >= (int)sizeof(line)) {
        n = (int)sizeof(line) - 1;
        line[n - 1] = '\n';
    }
    make_room(n);
    memcpy(s_ring + s_len, line, (size_t)n);
    s_len += n;
}

static int write_all(int fd, const char *s, int n)
{
    return n > 0 ? hal_fs_write(fd, s, n) : 0;
}

/* Adds the ring to <id>.log (rotating a big one) and empties it. */
static void flush(void)
{
    if (!s_id[0] || s_len == 0) {
        return;
    }
    char p[HAL_FS_PATH_MAX], old[HAL_FS_PATH_MAX];
    if (fs_mkdirs(APPLOG_DIR) < 0) {
        return;
    }
    path_of(".log", p, sizeof(p));
    hal_fs_entry_t e;
    if (hal_fs_stat(p, &e) == 0 && e.size + (uint32_t)s_len > APPLOG_FILE_MAX) {
        path_of(".old.log", old, sizeof(old));
        hal_fs_remove(old);
        hal_fs_rename(p, old);
    }
    int fd = hal_fs_open(p, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        LOG_W(TAG, "%s: cannot write its log (%d)", s_id, fd);
        return;
    }
    char head[64], when[24];
    stamp(when, sizeof(when));
    int hn = snprintf(head, sizeof(head), "-- %s %s%s\n", when, s_version,
                      s_cut ? " (earlier lines dropped)" : "");
    write_all(fd, head, hn);
    write_all(fd, s_ring, s_len);
    hal_fs_close(fd);
    s_len = 0;
    s_cut = false;
}

void applog_begin(const char *id, const char *version)
{
    snprintf(s_id, sizeof(s_id), "%s", id ? id : "");
    snprintf(s_version, sizeof(s_version), "%s", version ? version : "");
    s_len = 0;
    s_cut = false;
}

void applog_end(void)
{
    flush();
    s_id[0] = '\0';
}

void applog_crash(const char *reason)
{
    if (!s_id[0]) {
        return;
    }
    char p[HAL_FS_PATH_MAX];
    if (fs_mkdirs(APPLOG_DIR) < 0) {
        return;
    }
    path_of(".crash.txt", p, sizeof(p));
    int fd = hal_fs_open(p, HAL_FS_WRITE);
    if (fd >= 0) {
        char head[256], when[24];
        stamp(when, sizeof(when));
        const pkg_t *pk = pkg_find(s_id);
        int n = snprintf(head, sizeof(head),
                         "App: %s (%s) %s\nTime: %s\nSystem: Almanac %s, pda.h revision %d\n\n",
                         pk ? pk->info.name : s_id, s_id, s_version, when, PDA_VERSION,
                         PDA_API_REVISION);
        write_all(fd, head, n);
        write_all(fd, "Reason:\n", 8);
        /* tabs (a Lua traceback's) as two spaces: they read the same everywhere */
        for (const char *r = reason ? reason : "?"; *r;) {
            size_t run = strcspn(r, "\t");
            write_all(fd, r, (int)run);
            r += run;
            if (*r == '\t') {
                write_all(fd, "  ", 2);
                r++;
            }
        }
        write_all(fd, "\n\nLast lines of its log:\n", 25);
        int from = s_len > APPLOG_TAIL ? s_len - APPLOG_TAIL : 0;
        while (from > 0 && from < s_len && s_ring[from - 1] != '\n') {
            from++; /* from a line's start */
        }
        write_all(fd, s_ring + from, s_len - from);
        if (s_len == 0) {
            write_all(fd, "(none)\n", 7);
        }
        hal_fs_close(fd);
    }
    LOG_E(TAG, "%s: crash report in %s", s_id, p);
    flush(); /* its log too: the device may restart now */
}

/* ---- pda.h revision 48 ---- */

void pda_crash_report(const char *reason)
{
    applog_crash(reason);
}

int pda_last_crash(char *out, int cap)
{
    if (!out || cap < 1) {
        return PDA_E_INVAL;
    }
    out[0] = '\0';
    if (!s_id[0]) {
        return PDA_E_NOENT;
    }
    char p[HAL_FS_PATH_MAX], old[HAL_FS_PATH_MAX];
    path_of(".crash.txt", p, sizeof(p));
    int n = fs_read_file(p, out, cap);
    if (n == HAL_FS_ENOSPC) {
        return PDA_E_LIMIT;
    }
    if (n < 0) {
        out[0] = '\0';
        return PDA_E_NOENT;
    }
    path_of(".crash.old.txt", old, sizeof(old)); /* read: kept for Desktop, not given again */
    hal_fs_remove(old);
    hal_fs_rename(p, old);
    return n;
}
