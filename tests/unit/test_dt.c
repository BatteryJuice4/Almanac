/* test_dt.c — calendar arithmetic and date formatting. */
#include <string.h>

#include "os/alarm.h"
#include "os/dt.h"
#include "os/recid.h"
#include "test.h"

int main(void)
{
    CHECK_EQ(dt_days_from_civil(1970, 1, 1), 0);
    CHECK_EQ(dt_days_from_civil(2000, 3, 1), 11017);
    CHECK_EQ(dt_days_from_civil(2026, 1, 1), 20454);
    /* Round trip every day for 200 years. */
    int bad = 0;
    for (int32_t d = 0; d < 73000; d++) {
        int y, m, dd;
        dt_civil_from_days(d, &y, &m, &dd);
        if (dt_days_from_civil(y, m, dd) != d || dd < 1 || dd > dt_days_in_month(y, m)) {
            bad++;
        }
    }
    CHECK_EQ(bad, 0);

    CHECK(dt_is_leap(2000) && dt_is_leap(2024) && !dt_is_leap(1900) && !dt_is_leap(2026));
    CHECK_EQ(dt_days_in_month(2024, 2), 29);
    CHECK_EQ(dt_days_in_month(2026, 2), 28);
    CHECK_EQ(dt_weekday(1970, 1, 1), 4);   /* Thursday */
    CHECK_EQ(dt_weekday(2026, 11, 19), 4); /* Thursday */
    CHECK_EQ(dt_weekday(2026, 11, 22), 0); /* Sunday */

    dt_t t;
    dt_from_secs(1767225600LL + 13 * 3600 + 5 * 60 + 9, &t); /* 2026-01-01 13:05:09 */
    CHECK_EQ(t.year, 2026);
    CHECK_EQ(t.month, 1);
    CHECK_EQ(t.day, 1);
    CHECK_EQ(t.hour, 13);
    CHECK_EQ(t.min, 5);
    CHECK_EQ(t.sec, 9);
    CHECK_EQ(t.wday, 4);
    CHECK_EQ(dt_to_secs(&t), 1767225600LL + 13 * 3600 + 5 * 60 + 9);
    CHECK_EQ(dt_day_of(-1), -1);

    char s[32];
    dt_format_time(0, 5, s, sizeof(s));
    CHECK(!strcmp(s, "12:05 am"));
    dt_format_time(13, 30, s, sizeof(s));
    CHECK(!strcmp(s, "1:30 pm"));
    dt_format_date_wday(2026, 11, 20, s, sizeof(s));
    CHECK(!strcmp(s, "Fri 11/20/26"));
    dt_format_date_long(2026, 2, 3, s, sizeof(s));
    CHECK(!strcmp(s, "Feb 3, 2026"));

    int y, m, d;
    CHECK(dt_parse_iso_date("2024-02-29", &y, &m, &d) && y == 2024 && m == 2 && d == 29);
    CHECK(!dt_parse_iso_date("2026-02-29", &y, &m, &d));
    CHECK(!dt_parse_iso_date("2026-13-01", &y, &m, &d));
    CHECK(!dt_parse_iso_date("2026-01-01x", &y, &m, &d));
    CHECK(!dt_parse_iso_date("tomorrow", &y, &m, &d));
    dt_format_iso_date(2026, 3, 4, s, sizeof(s));
    CHECK(!strcmp(s, "2026-03-04"));

    /* Next daily alarm: later today, or tomorrow if the time has passed (or is now). */
    int64_t day = 1767225600LL; /* 2026-01-01 00:00 */
    CHECK_EQ(alarm_next_daily(day + 6 * 3600, 7 * 60), day + 7 * 3600);
    CHECK_EQ(alarm_next_daily(day + 7 * 3600, 7 * 60), day + 86400 + 7 * 3600);
    CHECK_EQ(alarm_next_daily(day + 23 * 3600, 0), day + 86400);
    alarm_set(ALARM_DATEBOOK, day + 50, "a", NULL);
    alarm_set(ALARM_CLOCK, day + 40, "b", NULL);
    CHECK_EQ(alarm_next(), day + 40);
    alarm_set(ALARM_CLOCK, -1, NULL, NULL);
    CHECK_EQ(alarm_next(), day + 50);
    CHECK_EQ(alarm_get(ALARM_CLOCK), -1);

    /* Styles (Settings > Date and Time): the clock, the date's order, the week's first day. */
    char f[32];
    dt_format_time(0, 5, f, sizeof(f));
    CHECK(!strcmp(f, "12:05 am"));
    dt_set_style(true, DT_DMY, 1);
    dt_format_time(0, 5, f, sizeof(f));
    CHECK(!strcmp(f, "00:05"));
    dt_format_date_short(2026, 3, 9, f, sizeof(f));
    CHECK(!strcmp(f, "9/3/26"));
    dt_format_month_day(3, 9, f, sizeof(f));
    CHECK(!strcmp(f, "9 Mar"));
    CHECK_EQ(dt_week_col(0), 6); /* Sunday is the last column */
    CHECK_EQ(dt_week_col(1), 0);
    for (int i = 0; i < 7; i++) {
        CHECK_EQ(dt_week_col(dt_col_wday(i)), i);
    }
    dt_set_style(true, DT_ISO, 6);
    dt_format_date_short(2026, 3, 9, f, sizeof(f));
    CHECK(!strcmp(f, "2026-03-09"));
    CHECK_EQ(dt_col_wday(0), 6);
    dt_set_style(true, DT_DOTS, 0);
    dt_format_date_short(2026, 3, 9, f, sizeof(f));
    CHECK(!strcmp(f, "9.3.26"));
    dt_set_style(false, 99, 99); /* a damaged setting: as it came */
    CHECK_EQ(dt_order(), DT_MDY);
    CHECK_EQ(dt_week_start(), 0);
    dt_format_date_short(2026, 3, 9, f, sizeof(f));
    CHECK(!strcmp(f, "3/9/26"));

    /* Record change times (os/recid.h): both forms, UTC only, real dates only. */
    char rt[32];
    CHECK(recid_format_basic(1795534200, rt, sizeof(rt)) && !strcmp(rt, "20261124T153000Z"));
    CHECK(recid_format_iso(1795534200, rt, sizeof(rt)) && !strcmp(rt, "2026-11-24T15:30:00Z"));
    CHECK(!recid_format_iso(0, rt, sizeof(rt)) && !rt[0]);
    CHECK_EQ(recid_parse_time("20261124T153000Z"), 1795534200);
    CHECK_EQ(recid_parse_time("2026-11-24T15:30:00Z"), 1795534200);
    CHECK_EQ(recid_parse_time("20261124T153000"), 0); /* local time: not used */
    CHECK_EQ(recid_parse_time("2026-02-30T00:00:00Z"), 0);
    CHECK_EQ(recid_parse_time("2026-11-24T15:30:00Zx"), 0);
    CHECK_EQ(recid_parse_time("2026-11-24"), 0);
    CHECK_EQ(recid_now(), 0); /* the fake clock was never set */
    char id[RECID_LEN + 1], id2[RECID_LEN + 1];
    recid_new(id, sizeof(id));
    recid_new(id2, sizeof(id2));
    CHECK_EQ(strlen(id), RECID_LEN);
    CHECK(id[14] == '4' && strchr("89ab", id[19]) && strcmp(id, id2) != 0);

    TEST_MAIN_END();
}
