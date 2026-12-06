/*
 * gpx.c — GPS tracks as GPX 1.1 files (gpx.h, docs/gps.md).
 */
#include "os/gpx.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"

#define TAIL_LEN ((int)sizeof(GPX_TAIL) - 1)
#define LOOK     1024 /* how far back from the end a repair looks for the last point */

static void iso(int64_t utc, char *out, int cap)
{
    dt_t t;
    dt_from_secs(utc, &t);
    snprintf(out, (size_t)cap, "%04d-%02d-%02dT%02d:%02d:%02dZ", t.year, t.month, t.day, t.hour,
             t.min, t.sec);
}

/* Degrees x 10^7 as "-12.3456789" (no floating point in printf on the device). */
static int deg(int32_t e7, char *out, int cap)
{
    uint32_t a = e7 < 0 ? (uint32_t)(-(int64_t)e7) : (uint32_t)e7;
    return snprintf(out, (size_t)cap, "%s%lu.%07lu", e7 < 0 ? "-" : "", (unsigned long)(a / 10000000u),
                    (unsigned long)(a % 10000000u));
}

int gpx_format_point(const gpx_pt_t *p, char *out, int cap)
{
    char la[16], lo[16], t[40], ele[32] = "";
    deg(p->lat_e7, la, sizeof(la));
    deg(p->lon_e7, lo, sizeof(lo));
    iso(p->utc, t, sizeof(t));
    if (p->has_ele) {
        int32_t c = p->ele_cm;
        uint32_t a = c < 0 ? (uint32_t)(-(int64_t)c) : (uint32_t)c;
        snprintf(ele, sizeof(ele), "<ele>%s%lu.%02lu</ele>", c < 0 ? "-" : "",
                 (unsigned long)(a / 100), (unsigned long)(a % 100));
    }
    return snprintf(out, (size_t)cap, "   <trkpt lat=\"%s\" lon=\"%s\">%s<time>%s</time></trkpt>\n", la,
                    lo, ele, t);
}

int gpx_create(const char *path, const char *name, int64_t utc)
{
    fs_writer_t w;
    int rc = fs_writer_open(&w, path);
    if (rc != 0) {
        return rc;
    }
    char t[40];
    iso(utc, t, sizeof(t));
    fs_writer_puts(&w, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<gpx version=\"1.1\" creator=\"Almanac\" "
                       "xmlns=\"http://www.topografix.com/GPX/1/1\">\n <metadata><name>");
    fs_writer_puts(&w, name); /* our own names: digits, '-', ':' and spaces */
    fs_writer_printf(&w, "</name><time>%s</time></metadata>\n <trk><name>", t);
    fs_writer_puts(&w, name);
    fs_writer_puts(&w, "</name>\n  <trkseg>\n" GPX_TAIL);
    return fs_writer_commit(&w);
}

/* The last occurrence of `pat` in buf[0..n). */
static int last_of(const char *buf, int n, const char *pat)
{
    int k = (int)strlen(pat);
    for (int i = n - k; i >= 0; i--) {
        if (!memcmp(buf + i, pat, (size_t)k)) {
            return i;
        }
    }
    return -1;
}

/* Where the points end: the size without the tail, or after the last whole point of a
 * file cut short. < 0 if the file is not one of ours. */
static int32_t body_end(const char *path)
{
    hal_fs_entry_t st;
    int rc = hal_fs_stat(path, &st);
    if (rc < 0) {
        return rc;
    }
    int32_t size = (int32_t)st.size;
    char buf[LOOK];
    int32_t from = size > LOOK ? size - LOOK : 0;
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    int n = hal_fs_seek(fd, (uint32_t)from) == from ? hal_fs_read(fd, buf, (int)(size - from)) : -1;
    hal_fs_close(fd);
    if (n != size - from) {
        return HAL_FS_EIO;
    }
    if (n >= TAIL_LEN && !memcmp(buf + n - TAIL_LEN, GPX_TAIL, TAIL_LEN)) {
        return size - TAIL_LEN;
    }
    /* Cut short: after the last whole point, or the segment's start. */
    int at = last_of(buf, n, "</trkpt>\n");
    if (at >= 0) {
        return from + at + 9;
    }
    at = last_of(buf, n, "<trkseg>\n");
    return at >= 0 ? from + at + 9 : HAL_FS_EINVAL;
}

int gpx_append(const char *path, const gpx_pt_t *pts, int n, bool new_segment)
{
    int32_t end = body_end(path);
    if (end < 0) {
        return (int)end;
    }
    int rc = hal_fs_truncate(path, (uint32_t)end);
    if (rc < 0) {
        return rc;
    }
    int fd = hal_fs_open(path, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        return fd;
    }
    rc = 0;
    if (new_segment) {
        static const char seg[] = "  </trkseg>\n  <trkseg>\n";
        rc = hal_fs_write(fd, seg, (int)sizeof(seg) - 1);
    }
    char line[160];
    for (int i = 0; i < n && rc >= 0; i++) {
        int len = gpx_format_point(&pts[i], line, sizeof(line));
        rc = hal_fs_write(fd, line, len);
    }
    if (rc >= 0) {
        rc = hal_fs_write(fd, GPX_TAIL, TAIL_LEN);
    }
    int rc2 = hal_fs_close(fd);
    return rc < 0 ? rc : rc2 < 0 ? rc2 : 0;
}
