/* powerlog.c — the power history (powerlog.h). */
#include "os/powerlog.h"

#include <string.h>

#include "hal.h"
#include "os/battery.h"
#include "os/fs.h"

#define REC  8
#define TMP  POWERLOG_FILE "~"

static bool s_plugged, s_known;
static uint64_t s_last_sample; /* hal_time_ms of the last record */

static void put(uint8_t *b, const powerlog_rec_t *r)
{
    b[0] = (uint8_t)r->time;
    b[1] = (uint8_t)(r->time >> 8);
    b[2] = (uint8_t)(r->time >> 16);
    b[3] = (uint8_t)(r->time >> 24);
    b[4] = r->kind;
    b[5] = (uint8_t)r->percent;
    b[6] = (uint8_t)r->mv;
    b[7] = (uint8_t)(r->mv >> 8);
}

static void get(const uint8_t *b, powerlog_rec_t *r)
{
    r->time = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    r->kind = b[4];
    r->percent = (int8_t)b[5];
    r->mv = (uint16_t)(b[6] | b[7] << 8);
}

static bool plugged(void)
{
    return (hal_power_source() & (HAL_PWR_USB | HAL_PWR_WIRELESS)) != 0;
}

void powerlog_init(void)
{
    hal_fs_entry_t st;
    s_plugged = plugged();
    s_known = true;
    if (hal_fs_stat(POWERLOG_FILE, &st) != 0 || st.size <= 2u * POWERLOG_MAX * REC) {
        return;
    }
    /* Keep the newest POWERLOG_MAX records: copy them to a new file, then swap it in. */
    int in = hal_fs_open(POWERLOG_FILE, HAL_FS_READ);
    int out = in >= 0 ? hal_fs_open(TMP, HAL_FS_WRITE) : -1;
    uint32_t from = (st.size / REC - POWERLOG_MAX) * REC;
    bool ok = in >= 0 && out >= 0 && hal_fs_seek(in, from) == (int32_t)from;
    uint8_t buf[256];
    int n;
    while (ok && (n = hal_fs_read(in, buf, (int)sizeof(buf))) > 0) {
        ok = hal_fs_write(out, buf, n) == n;
    }
    if (in >= 0) {
        hal_fs_close(in);
    }
    if (out >= 0 && hal_fs_close(out) < 0) {
        ok = false;
    }
    if (ok) {
        hal_fs_rename(TMP, POWERLOG_FILE);
    } else {
        hal_fs_remove(TMP);
    }
}

void powerlog_note(int kind)
{
    int64_t now = hal_rtc_get();
    if (now < 1577836800 || now > (int64_t)UINT32_MAX) { /* clock not set */
        return;
    }
    int mv = hal_battery_mv();
    powerlog_rec_t r = {.time = (uint32_t)now,
                        .kind = (uint8_t)kind,
                        .percent = (int8_t)(mv > 0 ? battery_percent_of(mv, hal_power_source()) : -1),
                        .mv = (uint16_t)(mv > 0 && mv < 65535 ? mv : 0)};
    uint8_t b[REC];
    put(b, &r);
    int fd = hal_fs_open(POWERLOG_FILE, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd >= 0) {
        hal_fs_write(fd, b, REC);
        hal_fs_close(fd);
    }
    s_last_sample = hal_time_ms();
}

void powerlog_power_changed(void)
{
    bool p = plugged();
    if (s_known && p != s_plugged) {
        powerlog_note(p ? PWRLOG_PLUG : PWRLOG_UNPLUG);
    }
    s_plugged = p;
    s_known = true;
}

void powerlog_tick(void)
{
    if (hal_time_ms() - s_last_sample >= (uint64_t)POWERLOG_SAMPLE_S * 1000u) {
        powerlog_note(PWRLOG_SAMPLE);
    }
}

int powerlog_read(powerlog_rec_t *out, int max)
{
    hal_fs_entry_t st;
    int rc = hal_fs_stat(POWERLOG_FILE, &st);
    if (rc < 0) {
        return rc == HAL_FS_ENOENT ? 0 : rc;
    }
    uint32_t total = st.size / REC;
    uint32_t want = max < 0 ? 0 : (uint32_t)max < total ? (uint32_t)max : total;
    if (!want) {
        return 0;
    }
    int fd = hal_fs_open(POWERLOG_FILE, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    uint32_t from = (total - want) * REC;
    int n = 0;
    if (hal_fs_seek(fd, from) == (int32_t)from) {
        uint8_t b[REC];
        while ((uint32_t)n < want && hal_fs_read(fd, b, REC) == REC) {
            get(b, &out[n++]);
        }
    }
    hal_fs_close(fd);
    return n;
}

int powerlog_hours_left(const powerlog_rec_t *r, int n, int percent)
{
    bool on_power = false;
    const powerlog_rec_t *last = NULL; /* the reading before, on battery since */
    int64_t secs = 0;
    int used = 0;
    for (int i = 0; i < n; i++) {
        if (r[i].kind == PWRLOG_PLUG || r[i].kind == PWRLOG_START) {
            on_power = r[i].kind == PWRLOG_PLUG; /* a battery swap starts afresh too */
            last = NULL;
        } else if (r[i].kind == PWRLOG_UNPLUG) {
            on_power = false;
        }
        if (on_power || r[i].percent < 0) {
            continue;
        }
        if (last && r[i].time > last->time && r[i].percent <= last->percent + 2) {
            secs += r[i].time - last->time;
            used += last->percent - r[i].percent;
        }
        last = &r[i];
    }
    if (percent < 0 || secs < 12 * 3600 || used < 3) {
        return -1;
    }
    return (int)(secs * percent / used / 3600);
}
