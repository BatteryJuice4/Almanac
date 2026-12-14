#include "os/dt.h"

#include <stdio.h>
#include <string.h>

const char *const dt_month_names[12] = {"January", "February", "March",     "April",
                                        "May",     "June",     "July",      "August",
                                        "September", "October", "November", "December"};
const char *const dt_month_short[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char *const dt_wday_short[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

static const char *same(const char *s)
{
    return s;
}

static const char *(*s_tr)(const char *english) = same;

void dt_set_tr(const char *(*tr)(const char *english))
{
    s_tr = tr;
}

/* Howard Hinnant's days_from_civil / civil_from_days (public domain algorithms). */
int32_t dt_days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int32_t)(era * 146097 + doe - 719468);
}

void dt_civil_from_days(int32_t z, int *y, int *m, int *d)
{
    z += 719468;
    int32_t era = (z >= 0 ? z : z - 146096) / 146097;
    int doe = (int)(z - era * 146097);
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int yy = yoe + (int)era * 400;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = yy + (*m <= 2);
}

bool dt_is_leap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

int dt_days_in_month(int y, int m)
{
    static const int8_t n[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) {
        return 0;
    }
    return n[m - 1] + (m == 2 && dt_is_leap(y));
}

int dt_weekday(int y, int m, int d)
{
    int32_t days = dt_days_from_civil(y, m, d);
    int w = (int)((days + 4) % 7); /* 1970-01-01 was a Thursday */
    return w < 0 ? w + 7 : w;
}

int32_t dt_day_of(int64_t secs)
{
    int64_t d = secs / 86400;
    if (secs < 0 && secs % 86400) {
        d--;
    }
    return (int32_t)d;
}

void dt_from_secs(int64_t secs, dt_t *out)
{
    int32_t days = dt_day_of(secs);
    int64_t rem = secs - (int64_t)days * 86400;
    int y, m, d;
    dt_civil_from_days(days, &y, &m, &d);
    out->year = (int16_t)y;
    out->month = (int8_t)m;
    out->day = (int8_t)d;
    out->hour = (int8_t)(rem / 3600);
    out->min = (int8_t)(rem / 60 % 60);
    out->sec = (int8_t)(rem % 60);
    out->wday = (int8_t)dt_weekday(y, m, d);
}

int64_t dt_to_secs(const dt_t *t)
{
    return (int64_t)dt_days_from_civil(t->year, t->month, t->day) * 86400 + t->hour * 3600 +
           t->min * 60 + t->sec;
}

static bool s_h24;
static uint8_t s_order, s_week;

void dt_set_style(bool h24, int order, int week_start)
{
    s_h24 = h24;
    s_order = (uint8_t)(order >= 0 && order < DT_ORDERS ? order : DT_MDY);
    s_week = (uint8_t)(week_start >= 0 && week_start < 7 ? week_start : 0);
}

bool dt_h24(void)
{
    return s_h24;
}

int dt_order(void)
{
    return s_order;
}

int dt_week_start(void)
{
    return s_week;
}

int dt_week_col(int wday)
{
    return (wday - s_week + 7) % 7;
}

int dt_col_wday(int col)
{
    return (col + s_week) % 7;
}

void dt_format_time_tight(int hour, int min, char *out, int cap)
{
    if (s_h24) {
        snprintf(out, (size_t)cap, "%02d:%02d", hour, min);
    } else {
        snprintf(out, (size_t)cap, "%d:%02d", hour % 12 == 0 ? 12 : hour % 12, min);
    }
}

void dt_format_time(int hour, int min, char *out, int cap)
{
    char t[16];
    dt_format_time_tight(hour, min, t, sizeof(t));
    snprintf(out, (size_t)cap, "%s%s", t, s_h24 ? "" : hour < 12 ? " am" : " pm");
}

void dt_format_hour(int hour, char *out, int cap)
{
    if (s_h24) {
        snprintf(out, (size_t)cap, "%02d:00", hour);
    } else {
        snprintf(out, (size_t)cap, "%d %s", hour % 12 == 0 ? 12 : hour % 12,
                 hour < 12 ? "am" : "pm");
    }
}

/* Whether a month's name is written the Japanese way, "11月": then dates are too, whatever the
 * order chosen for the short ones: 2026年11月19日. */
static bool ja_month(const char *mon)
{
    size_t n = strlen(mon);
    return n > 3 && !strcmp(mon + n - 3, "\xe6\x9c\x88");
}

void dt_format_month_year(int y, int m, char *out, int cap)
{
    const char *mon = s_tr(dt_month_names[(m + 11) % 12]);
    if (ja_month(mon)) {
        snprintf(out, (size_t)cap, "%d\xe5\xb9\xb4%s", y, mon);
    } else {
        snprintf(out, (size_t)cap, "%s %d", mon, y);
    }
}

void dt_format_month_day(int m, int d, char *out, int cap)
{
    const char *mon = s_tr(dt_month_short[(m + 11) % 12]);
    if (ja_month(mon)) {
        snprintf(out, (size_t)cap, "%s%d\xe6\x97\xa5", mon, d);
        return;
    }
    if (s_order == DT_MDY) {
        snprintf(out, (size_t)cap, "%s %d", mon, d);
    } else {
        snprintf(out, (size_t)cap, "%d %s", d, mon);
    }
}

void dt_format_date_short(int y, int m, int d, char *out, int cap)
{
    switch (s_order) {
    case DT_DMY:
        snprintf(out, (size_t)cap, "%d/%d/%02d", d, m, y % 100);
        break;
    case DT_DOTS:
        snprintf(out, (size_t)cap, "%d.%d.%02d", d, m, y % 100);
        break;
    case DT_ISO:
        dt_format_iso_date(y, m, d, out, cap);
        break;
    default:
        snprintf(out, (size_t)cap, "%d/%d/%02d", m, d, y % 100);
        break;
    }
}

void dt_format_date_wday(int y, int m, int d, char *out, int cap)
{
    char date[32];
    dt_format_date_short(y, m, d, date, sizeof(date));
    snprintf(out, (size_t)cap, "%s %s", s_tr(dt_wday_short[dt_weekday(y, m, d)]), date);
}

void dt_format_date_long(int y, int m, int d, char *out, int cap)
{
    char md[24];
    dt_format_month_day(m, d, md, sizeof(md));
    if (ja_month(s_tr(dt_month_short[(m + 11) % 12]))) {
        snprintf(out, (size_t)cap, "%d\xe5\xb9\xb4%s", y, md);
        return;
    }
    snprintf(out, (size_t)cap, s_order == DT_MDY ? "%s, %d" : "%s %d", md, y);
}

void dt_format_date_full(int y, int m, int d, char *out, int cap)
{
    char date[40];
    dt_format_date_long(y, m, d, date, sizeof(date));
    const char *day = s_tr(dt_wday_short[dt_weekday(y, m, d)]);
    bool ja = ja_month(s_tr(dt_month_short[(m + 11) % 12]));
    snprintf(out, (size_t)cap, ja ? "%s (%s)" : "%s, %s", ja ? date : day, ja ? day : date);
}

bool dt_parse_iso_date(const char *s, int *y, int *m, int *d)
{
    int yy, mm, dd;
    char extra;
    if (sscanf(s, "%4d-%2d-%2d%c", &yy, &mm, &dd, &extra) != 3) {
        return false;
    }
    if (yy < 1970 || yy > 9999 || mm < 1 || mm > 12 || dd < 1 || dd > dt_days_in_month(yy, mm)) {
        return false;
    }
    *y = yy;
    *m = mm;
    *d = dd;
    return true;
}

void dt_format_iso_date(int y, int m, int d, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%04d-%02d-%02d", y, m, d);
}
