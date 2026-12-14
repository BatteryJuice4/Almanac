/*
 * dt.h — calendar arithmetic on local time (seconds since 1970-01-01, as os/tz.h gives
 * from the RTC's UTC). Proleptic Gregorian, years 1970..9999.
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

/* How the user likes times and dates (Settings > Date and Time; os_apply_style() sets it).
 * Until it is set: 4:05 pm, 11/20/26, weeks from Sunday. */
typedef enum {
    DT_MDY,  /* 11/20/26, Nov 20, 2026 */
    DT_DMY,  /* 20/11/26, 20 Nov 2026 */
    DT_DOTS, /* 20.11.26, 20 Nov 2026 */
    DT_ISO,  /* 2026-11-20, 20 Nov 2026 */
    DT_ORDERS
} dt_order_t;
/* Names of months and days in the dates below in the user's language (os/tr.h); English
 * until it is set, and always in dt_month_names and the others: files use those. */
void dt_set_tr(const char *(*tr)(const char *english));
void dt_set_style(bool h24, int order, int week_start); /* week_start: 0 Sunday .. 6 */
bool dt_h24(void);
int dt_order(void);
int dt_week_start(void);
/* A weekday's column in a calendar (0..6), and the weekday of a column. */
int dt_week_col(int wday);
int dt_col_wday(int col);

/* "4:05 pm", "16:05" */
void dt_format_time(int hour, int min, char *out, int cap);
/* For narrow columns: "4:05", "16:05" */
void dt_format_time_tight(int hour, int min, char *out, int cap);
/* "4 pm", "16:00" */
void dt_format_hour(int hour, char *out, int cap);
/* "Nov 20", "20 Nov" */
void dt_format_month_day(int m, int d, char *out, int cap);
/* "11/20/26" */
void dt_format_date_short(int y, int m, int d, char *out, int cap);
/* "Fri 11/20/26" */
void dt_format_date_wday(int y, int m, int d, char *out, int cap);
/* "Nov 20, 2026" */
void dt_format_date_long(int y, int m, int d, char *out, int cap);
/* The same after its weekday: "Fri, Nov 20, 2026". */
void dt_format_date_full(int y, int m, int d, char *out, int cap);
/* "November 2026" */
void dt_format_month_year(int y, int m, char *out, int cap);

/* ISO dates "YYYY-MM-DD": parse (false if invalid) and format. */
bool dt_parse_iso_date(const char *s, int *y, int *m, int *d);
void dt_format_iso_date(int y, int m, int d, char *out, int cap);

#endif
