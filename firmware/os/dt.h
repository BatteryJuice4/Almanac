/*
 * dt.h — calendar arithmetic on the RTC's clock (seconds since 1970-01-01 local time;
 * there are no time zones on the device). Proleptic Gregorian, years 1970..9999.
 */
#ifndef PDA_OS_DT_H
#define PDA_OS_DT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t year;
    int8_t month; /* 1..12 */
    int8_t day;   /* 1..31 */
    int8_t hour, min, sec;
    int8_t wday; /* 0 = Sunday */
} dt_t;

/* Days since 1970-01-01 for a date, and back. */
int32_t dt_days_from_civil(int y, int m, int d);
void dt_civil_from_days(int32_t days, int *y, int *m, int *d);

void dt_from_secs(int64_t secs, dt_t *out);
int64_t dt_to_secs(const dt_t *t);

int dt_days_in_month(int y, int m);
bool dt_is_leap(int y);
int dt_weekday(int y, int m, int d); /* 0 = Sunday */

/* Day number (dt_days_from_civil) of "today" for a clock reading. */
int32_t dt_day_of(int64_t secs);

extern const char *const dt_month_names[12];  /* "January" */
extern const char *const dt_month_short[12];  /* "Jan" */
extern const char *const dt_wday_short[7];    /* "Sun" */

/* "4:05 pm" */
void dt_format_time(int hour, int min, char *out, int cap);
/* "11/20/26" */
void dt_format_date_short(int y, int m, int d, char *out, int cap);
/* "Fri 11/20/26" */
void dt_format_date_wday(int y, int m, int d, char *out, int cap);
/* "Nov 20, 2026" */
void dt_format_date_long(int y, int m, int d, char *out, int cap);

/* ISO dates "YYYY-MM-DD": parse (false if invalid) and format. */
bool dt_parse_iso_date(const char *s, int *y, int *m, int *d);
void dt_format_iso_date(int y, int m, int d, char *out, int cap);

#endif
