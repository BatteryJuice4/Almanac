#include "apps/weather/weather_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"

#define TAG "weather"
#define ROW_BYTES 44 /* a full row with its newline, a little more than the longest seen */

static int32_t tenths(int32_t milli)
{
    return milli >= 0 ? (milli + 50) / 100 : -((-milli + 50) / 100);
}

void wlog_from_reading(const env_reading_t *r, int64_t local, wlog_row_t *out)
{
    memset(out, 0, sizeof(*out));
    out->time = local - local % 60; /* whole minutes: the file keeps no seconds */
    out->has = (uint8_t)(r->has & (ENV_HAS_TEMP | ENV_HAS_HUMIDITY | ENV_HAS_PRESSURE | ENV_HAS_CO2));
    out->temp_dc = (int16_t)tenths(r->temp_mc);
    out->rh_dpct = (uint16_t)tenths(r->rh_mpct);
    out->press_dhpa = (uint16_t)((r->press_pa + 5) / 10);
    out->co2_ppm = (uint16_t)(r->co2_ppm > 65535 ? 65535 : r->co2_ppm < 0 ? 0 : r->co2_ppm);
}

/* "-3.4", "21.0" */
static int put_tenths(char *out, int cap, int v)
{
    return snprintf(out, (size_t)cap, "%s%d.%d", v < 0 ? "-" : "", abs(v) / 10, abs(v) % 10);
}

int wlog_format(const wlog_row_t *row, char *out, int cap)
{
    dt_t t;
    dt_from_secs(row->time, &t);
    int n = snprintf(out, (size_t)cap, "%04d-%02d-%02dT%02d:%02d,", t.year, t.month, t.day,
                     t.hour, t.min);
    if (row->has & ENV_HAS_TEMP) {
        n += put_tenths(out + n, cap - n, row->temp_dc);
    }
    n += snprintf(out + n, (size_t)(cap - n), ",");
    if (row->has & ENV_HAS_HUMIDITY) {
        n += put_tenths(out + n, cap - n, row->rh_dpct);
    }
    n += snprintf(out + n, (size_t)(cap - n), ",");
    if (row->has & ENV_HAS_PRESSURE) {
        n += put_tenths(out + n, cap - n, row->press_dhpa);
    }
    n += snprintf(out + n, (size_t)(cap - n), ",");
    if (row->has & ENV_HAS_CO2) {
        n += snprintf(out + n, (size_t)(cap - n), "%u", (unsigned)row->co2_ppm);
    }
    return n < cap ? n : cap - 1;
}

/* A number with at most one decimal, as tenths: "21.4" -> 214, "-3" -> -30, "1013.25" ->
 * 1013 2 (further digits dropped). False if `s..end` is not one. */
static bool get_tenths(const char *s, const char *end, int32_t *out)
{
    bool neg = false, digits = false;
    int32_t v = 0;
    int frac = -1;
    if (s < end && *s == '-') {
        neg = true;
        s++;
    }
    for (; s < end; s++) {
        if (*s == '.' && frac < 0) {
            frac = 0;
        } else if (*s >= '0' && *s <= '9') {
            digits = true;
            if (frac < 0) {
                if (v > 100000) {
                    return false;
                }
                v = v * 10 + (*s - '0');
            } else if (frac++ == 0) {
                v = v * 10 + (*s - '0');
            }
        } else {
            return false;
        }
    }
    if (!digits) {
        return false;
    }
    if (frac <= 0) {
        v *= 10;
    }
    *out = neg ? -v : v;
    return true;
}

bool wlog_parse(const char *line, wlog_row_t *out)
{
    memset(out, 0, sizeof(*out));
    int y, mo, d, h, mi, n = 0;
    if (sscanf(line, "%4d-%2d-%2dT%2d:%2d%n", &y, &mo, &d, &h, &mi, &n) != 5 || line[n] != ',' ||
        y < 1970 || y > 2099 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 ||
        mi < 0 || mi > 59) {
        return false; /* also the header */
    }
    dt_t t = {0};
    t.year = (int16_t)y;
    t.month = (int8_t)mo;
    t.day = (int8_t)d;
    t.hour = (int8_t)h;
    t.min = (int8_t)mi;
    out->time = dt_to_secs(&t);
    const char *p = line + n + 1;
    for (int field = 0; field < 4; field++) {
        const char *end = strchr(p, ',');
        if (!end) {
            end = p + strlen(p);
        }
        if (end > p) {
            int32_t v;
            if (field < 3 ? !get_tenths(p, end, &v) : !get_tenths(p, end, &v) || v % 10) {
                return false;
            }
            switch (field) {
            case 0:
                if (v < -1000 || v > 1500) {
                    return false;
                }
                out->temp_dc = (int16_t)v;
                out->has |= ENV_HAS_TEMP;
                break;
            case 1:
                if (v < 0 || v > 1000) {
                    return false;
                }
                out->rh_dpct = (uint16_t)v;
                out->has |= ENV_HAS_HUMIDITY;
                break;
            case 2:
                if (v < 3000 || v > 12000) {
                    return false;
                }
                out->press_dhpa = (uint16_t)v;
                out->has |= ENV_HAS_PRESSURE;
                break;
            default:
                if (v < 0 || v > 655350) {
                    return false;
                }
                out->co2_ppm = (uint16_t)(v / 10);
                out->has |= ENV_HAS_CO2;
                break;
            }
        }
        if (!*end) {
            break;
        }
        p = end + 1;
    }
    return true;
}

int wlog_append(const wlog_row_t *row)
{
    char line[WLOG_LINE_MAX + 2];
    bool fresh = !fs_exists(WLOG_PATH);
    if (fresh) {
        fs_mkdirs(FS_DATA_DIR);
    }
    int fd = hal_fs_open(WLOG_PATH, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        return fd;
    }
    int rc = 0;
    if (fresh) {
        rc = hal_fs_write(fd, WLOG_HEADER "\n", (int)sizeof(WLOG_HEADER));
    }
    int n = wlog_format(row, line, WLOG_LINE_MAX);
    line[n++] = '\n';
    if (rc >= 0) {
        rc = hal_fs_write(fd, line, n);
    }
    int rc2 = hal_fs_close(fd);
    return rc < 0 ? rc : rc2 < 0 ? rc2 : 0;
}

int wlog_load(int64_t since, wlog_row_t *rows, int cap)
{
    hal_fs_entry_t st;
    if (cap <= 0 || hal_fs_stat(WLOG_PATH, &st) < 0) {
        return 0;
    }
    fs_reader_t r;
    int rc = fs_reader_open(&r, WLOG_PATH);
    if (rc < 0) {
        return rc;
    }
    /* Only the end: `cap` rows' worth (the first, cut line is dropped below). */
    uint32_t want = (uint32_t)cap * ROW_BYTES;
    bool cut = st.size > want;
    if (cut) {
        hal_fs_seek(r.fd, st.size - want);
    }
    char line[WLOG_LINE_MAX + 8];
    int n = 0;
    while (fs_reader_line(&r, line, sizeof(line)) >= 0) {
        if (cut) {
            cut = false;
            continue;
        }
        wlog_row_t row;
        if (!wlog_parse(line, &row) || row.time < since) {
            continue;
        }
        if (n == cap) { /* keep the latest */
            memmove(rows, rows + 1, sizeof(*rows) * (size_t)(cap - 1));
            n--;
        }
        rows[n++] = row;
    }
    fs_reader_close(&r);
    return n;
}

int wlog_clear(void)
{
    int rc = hal_fs_remove(WLOG_PATH);
    return rc == HAL_FS_ENOENT ? 0 : rc;
}
