/* test_dt.c — calendar arithmetic and date formatting. */
#include <string.h>

#include "os/alarm.h"
#include "os/dt.h"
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

    TEST_MAIN_END();
}
