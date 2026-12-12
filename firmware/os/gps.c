/*
 * gps.c — the GPS module's service (gps.h, docs/gps.md).
 */
#include "os/gps.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/part.h"
#include "os/fs.h"
#include "os/gpx.h"
#include "os/os.h"
#include "os/tz.h"

#define TAG       "gps"
#define BUF_PTS   16    /* points kept before they go to the card */
#define FLUSH_MS  60000 /* and at least this often */
#define GAP_S     30    /* no fix for this long: the next point starts a new segment */
#define EVERY_DEF 5

static nmea_t s_nmea;
static uint64_t s_fix_ms; /* when the last valid fix came (0: none) */
static bool s_want;       /* an app asked for the location */
static bool s_rec;
static gps_track_t s_track;
static gpx_pt_t s_buf[BUF_PTS];
static int s_buf_n;
static bool s_new_seg;   /* the next point written starts a new segment */
static uint64_t s_flush_ms;
static int64_t s_last_utc; /* the last point's time */
static double s_last_lat, s_last_lon;

/* ---- The module ------------------------------------------------------------------------ */

bool gps_present(void)
{
    return part_src(PDA_FEAT_LOCATION) != PDA_HERE_NO;
}

bool gps_on(void)
{
    return gps_present() && part_powered(PDA_FEAT_LOCATION);
}

const nmea_fix_t *gps_fix(void)
{
    return &s_nmea.fix;
}

bool gps_fix_current(void)
{
    return s_nmea.fix.valid && s_fix_ms && hal_time_ms() - s_fix_ms < GPS_FRESH_MS && gps_on();
}

const nmea_sat_t *gps_sats(int *n)
{
    *n = gps_on() ? s_nmea.nsats : 0;
    return s_nmea.sats;
}

static void keep(void)
{
    part_keep_on(PDA_FEAT_LOCATION, s_rec || s_want);
}

void gps_want(bool on)
{
    s_want = on;
    keep();
}

bool gps_set_clock(void)
{
    if (!gps_fix_current() || !s_nmea.fix.has_time) {
        return false;
    }
    /* The fix arrived up to a second ago; its time is when it was measured. */
    int64_t utc = s_nmea.fix.utc + (int64_t)((hal_time_ms() - s_fix_ms) / 1000u);
    hal_rtc_set(utc);
    alarm_rearm_all(); /* every next occurrence depends on the time */
    LOG_I(TAG, "clock set from GPS");
    return true;
}

double gps_distance_m(double lat1, double lon1, double lat2, double lon2)
{
    const double r = 6371008.8, k = 3.14159265358979323846 / 180.0;
    double dlat = (lat2 - lat1) * k, dlon = (lon2 - lon1) * k;
    double a = sin(dlat / 2) * sin(dlat / 2) +
               cos(lat1 * k) * cos(lat2 * k) * sin(dlon / 2) * sin(dlon / 2);
    return 2 * r * atan2(sqrt(a), sqrt(1 - a));
}

/* ---- Recording ------------------------------------------------------------------------- */

const gps_track_t *gps_track(void)
{
    return &s_track;
}

bool gps_recording(void)
{
    return s_rec;
}

int gps_every(void)
{
    int s = cfg_get_int("gps.every", EVERY_DEF);
    return s >= 1 && s <= 3600 ? s : EVERY_DEF;
}

void gps_set_every(int secs)
{
    cfg_set_int("gps.every", secs);
}

static void path_of(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%s", GPS_TRACK_DIR, s_track.file);
}

void gps_flush(void)
{
    if (!s_rec || s_buf_n == 0) {
        return;
    }
    char path[HAL_FS_PATH_MAX];
    path_of(path, sizeof(path));
    int rc = gpx_append(path, s_buf, s_buf_n, s_new_seg);
    s_flush_ms = hal_time_ms();
    if (rc == 0) {
        s_buf_n = 0;
        s_new_seg = false;
        return;
    }
    LOG_W(TAG, "%d point(s) not written yet (%d)", s_buf_n, rc); /* kept; tried again */
}

static void add_point(void)
{
    const nmea_fix_t *f = &s_nmea.fix;
    if (s_buf_n == BUF_PTS) {
        gps_flush();
        if (s_buf_n == BUF_PTS) { /* the card is away: the oldest goes */
            memmove(s_buf, s_buf + 1, (BUF_PTS - 1) * sizeof(s_buf[0]));
            s_buf_n--;
            s_track.dropped++;
        }
    }
    if (s_track.last && f->utc - s_last_utc > GAP_S && s_buf_n == 0) {
        s_new_seg = true;
    }
    gpx_pt_t *p = &s_buf[s_buf_n++];
    p->lat_e7 = (int32_t)lround(f->lat * 1e7);
    p->lon_e7 = (int32_t)lround(f->lon * 1e7);
    p->has_ele = f->has_alt;
    p->ele_cm = f->has_alt ? (int32_t)lroundf(f->alt_m * 100.0f) : 0;
    p->utc = f->utc;
    if (s_track.points && f->utc - s_last_utc <= GAP_S) {
        s_track.dist_m += gps_distance_m(s_last_lat, s_last_lon, f->lat, f->lon);
    }
    s_track.points++;
    if (!s_track.start) {
        s_track.start = f->utc;
    }
    s_track.last = f->utc;
    s_last_utc = f->utc;
    s_last_lat = f->lat;
    s_last_lon = f->lon;
    if (hal_time_ms() - s_flush_ms >= FLUSH_MS) {
        gps_flush();
    }
}

/* After an epoch's sentences: a point if one is due. */
static void maybe_record(void)
{
    const nmea_fix_t *f = &s_nmea.fix;
    if (!s_rec || !f->valid || !f->has_time || f->fix < 2) {
        return;
    }
    if (s_track.last && f->utc - s_last_utc < gps_every()) {
        return;
    }
    add_point();
}

/* A decimal number at s (sscanf's %lf is not in the device's small C library). */
static bool dnum(const char *s, double *out)
{
    bool neg = *s == '-';
    s += neg;
    double v = 0, scale = 1;
    bool dot = false, any = false;
    for (; (*s >= '0' && *s <= '9') || (*s == '.' && !dot); s++) {
        if (*s == '.') {
            dot = true;
        } else if (dot) {
            v += (*s - '0') * (scale /= 10);
            any = true;
        } else {
            v = v * 10 + (*s - '0');
            any = true;
        }
    }
    *out = neg ? -v : v;
    return any;
}

/* "2026-12-06T10:15:05Z" into seconds since 1970. */
static bool iso_time(const char *s, int64_t *out)
{
    int v[6], at = 0;
    for (int i = 0; i < 6; i++) {
        int n = 0, digits = 0;
        while (s[at] >= '0' && s[at] <= '9' && digits < 4) {
            n = n * 10 + (s[at++] - '0');
            digits++;
        }
        if (!digits || (i < 5 && s[at] != "--T::"[i])) {
            return false;
        }
        at++;
        v[i] = n;
    }
    *out = (int64_t)dt_days_from_civil(v[0], v[1], v[2]) * 86400 + v[3] * 3600 + v[4] * 60 + v[5];
    return true;
}

/* The points and distance of a track recorded before a restart (it goes on). */
static void read_stats(const char *path)
{
    size_t mark = os_app_heap_mark(); /* at start-up, before any app */
    char *buf = os_app_alloc(1024 + 256 + 1);
    int fd = buf ? hal_fs_open(path, HAL_FS_READ) : -1;
    if (fd < 0) {
        os_app_heap_release(mark);
        return;
    }
    int keep_n = 0, n;
    while ((n = hal_fs_read(fd, buf + keep_n, 1024)) > 0) {
        n += keep_n;
        buf[n] = '\0';
        char *p = buf, *q;
        while ((q = strstr(p, "<trkpt lat=\"")) && strstr(q, "</trkpt>")) {
            double lat = 0, lon = 0;
            int64_t utc;
            char *lo = strstr(q, "lon=\""), *t = strstr(q, "<time>");
            if (lo && t && dnum(q + 12, &lat) && dnum(lo + 5, &lon) && iso_time(t + 6, &utc)) {
                if (s_track.points && utc - s_last_utc <= GAP_S) {
                    s_track.dist_m += gps_distance_m(s_last_lat, s_last_lon, lat, lon);
                }
                s_track.points++;
                if (!s_track.start) {
                    s_track.start = utc;
                }
                s_track.last = s_last_utc = utc;
                s_last_lat = lat;
                s_last_lon = lon;
            }
            p = strstr(q, "</trkpt>") + 8;
        }
        keep_n = n - (int)(p - buf); /* a point cut by the chunk: kept for the next */
        if (keep_n > 256) {
            keep_n = 0; /* not a point: nothing worth keeping */
        }
        memmove(buf, buf + n - keep_n, (size_t)keep_n);
    }
    hal_fs_close(fd);
    os_app_heap_release(mark);
}

bool gps_record_start(const char **why)
{
    static const char *reason;
    reason = NULL;
    if (s_rec) {
        return true;
    }
    if (!gps_present()) {
        reason = "Plug in the GPS module first.";
    } else if (!hal_fs_mounted("/sd")) {
        reason = "Insert the memory card: tracks are saved on it.";
    }
    if (reason) {
        if (why) {
            *why = reason;
        }
        return false;
    }
    int64_t now = hal_rtc_get();
    if (gps_fix_current() && s_nmea.fix.has_time) {
        now = s_nmea.fix.utc; /* the GPS clock is right even if ours is not */
    }
    dt_t t;
    dt_from_secs(tz_local(now), &t);
    memset(&s_track, 0, sizeof(s_track));
    snprintf(s_track.file, sizeof(s_track.file), "%04d-%02d-%02d_%02d%02d%02d.gpx", t.year, t.month,
             t.day, t.hour, t.min, t.sec);
    char path[HAL_FS_PATH_MAX], name[40];
    snprintf(name, sizeof(name), "%04d-%02d-%02d %02d:%02d", t.year, t.month, t.day, t.hour, t.min);
    path_of(path, sizeof(path));
    fs_mkdirs(GPS_TRACK_DIR);
    if (gpx_create(path, name, now) != 0) {
        if (why) {
            *why = "The track could not be saved on the card.";
        }
        return false;
    }
    s_rec = true;
    s_buf_n = 0;
    s_new_seg = false;
    s_flush_ms = hal_time_ms();
    cfg_set_str("gps.track", s_track.file);
    cfg_save();
    keep();
    LOG_I(TAG, "recording to %s", path);
    return true;
}

void gps_record_stop(void)
{
    if (!s_rec) {
        return;
    }
    gps_flush();
    s_rec = false;
    s_buf_n = 0;
    cfg_set_str("gps.track", "");
    cfg_save();
    keep();
    LOG_I(TAG, "recording stopped: %lu point(s)", (unsigned long)s_track.points);
}

void gps_init(void)
{
    nmea_init(&s_nmea);
    s_fix_ms = 0;
    s_want = false;
    s_rec = false;
    const char *file = cfg_get_str("gps.track", "");
    if (!file[0]) {
        return;
    }
    memset(&s_track, 0, sizeof(s_track));
    snprintf(s_track.file, sizeof(s_track.file), "%s", file);
    char path[HAL_FS_PATH_MAX];
    path_of(path, sizeof(path));
    hal_fs_entry_t st;
    /* built in, or a module that is in but not identified yet */
    bool here = gps_present() || hal_exp_present();
    if (!here || hal_fs_stat(path, &st) < 0) {
        LOG_W(TAG, "the recording of %s ends: %s", file,
              here ? "its file is gone" : "no module");
        cfg_set_str("gps.track", "");
        return;
    }
    read_stats(path);
    s_rec = true;
    s_flush_ms = hal_time_ms();
    s_new_seg = s_track.points > 0; /* time passed while restarting */
    keep();
    LOG_I(TAG, "recording to %s goes on (%lu points)", file, (unsigned long)s_track.points);
}

/* ---- Events ---------------------------------------------------------------------------- */

static void read_uart(void)
{
    uint8_t buf[256];
    unsigned got = 0;
    int n;
    while ((n = part_uart_read(PDA_FEAT_LOCATION, buf, sizeof(buf))) > 0) {
        got |= nmea_feed(&s_nmea, buf, n);
    }
    if (got & (NMEA_RMC | NMEA_GGA)) {
        if (s_nmea.fix.valid) {
            s_fix_ms = hal_time_ms();
        }
        if (got & NMEA_GGA) {
            maybe_record(); /* GGA ends the epoch's position (after RMC) */
        }
    }
    if (got) {
        const os_app_t *app = os_current_app();
        if (app && (s_want || !strcmp(app->name, "gps"))) {
            evt_post_ctl(EVT_EXP, GPS_EV_UPDATE, (int)got);
        }
    }
}

bool gps_handle(const evt_t *e)
{
    if (e->type == EVT_USB && e->ctl.value == HAL_USB_HOST) {
        gps_flush(); /* the card is about to be shared with the PC */
        return false;
    }
    if (!part_news(e)) {
        return false;
    }
    if (part_event(e, PDA_FEAT_LOCATION) == EXP_EV_REMOVED) {
        if (s_rec) {
            LOG_W(TAG, "the module was taken out: the recording stops");
            gps_record_stop();
        }
        nmea_init(&s_nmea);
        s_fix_ms = 0;
        return false;
    }
    if (!gps_present()) {
        return false;
    }
    switch (part_event(e, PDA_FEAT_LOCATION)) {
    case EXP_EV_READY:
        nmea_init(&s_nmea); /* powered afresh */
        s_fix_ms = 0;
        return false;
    case HAL_EXP_EV_UART:
        read_uart();
        return true;
    default:
        return false;
    }
}
