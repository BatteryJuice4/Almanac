#include "os/dt.h"

#include <stdio.h>

const char *const dt_month_names[12] = {"January", "February", "March",     "April",
                                        "May",     "June",     "July",      "August",
                                        "September", "October", "November", "December"};
const char *const dt_month_short[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char *const dt_wday_short[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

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

void dt_format_time(int hour, int min, char *out, int cap)
{
    int h12 = hour % 12 == 0 ? 12 : hour % 12;
    snprintf(out, (size_t)cap, "%d:%02d %s", h12, min, hour < 12 ? "am" : "pm");
}

void dt_format_date_short(int y, int m, int d, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%d/%d/%02d", m, d, y % 100);
}

void dt_format_date_wday(int y, int m, int d, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s %d/%d/%02d", dt_wday_short[dt_weekday(y, m, d)], m, d,
             y % 100);
}

void dt_format_date_long(int y, int m, int d, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s %d, %d", dt_month_short[(m - 1) % 12], d, y);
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
