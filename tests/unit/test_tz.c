/* test_tz.c — time zone rules (os/tz.c) and general repeat rules (dbk_rule.c). */
#include <string.h>

#include "apps/datebook/dbk_rule.h"
#include "os/dt.h"
#include "os/tz.h"
#include "test.h"

#define D(y, m, d) dt_days_from_civil(y, m, d)

static int64_t utc(int y, int mo, int d, int h, int mi)
{
    return (int64_t)D(y, mo, d) * 86400 + h * 3600 + mi * 60;
}

/* Occurrence days of `rule` from `start`, up to n, into out. Returns how many. */
static int expand(const char *rule, int32_t start, int start_min, int32_t *out, int n)
{
    dbk_rule_t r;
    char until[32];
    if (!dbk_rule_parse(rule, &r, until, sizeof(until))) {
        return -1;
    }
    int k = 0;
    int32_t d = start;
    while (k < n) {
        d = dbk_rule_next(&r, start, start_min, d, start + 366 * 12);
        if (d == INT32_MIN) {
            break;
        }
        out[k++] = d++;
    }
    return k;
}

#define EXPECT_DAYS(rule, start, ...)                                                              \
    do {                                                                                           \
        const int32_t want_[] = {__VA_ARGS__};                                                     \
        int n_ = (int)(sizeof(want_) / sizeof(want_[0]));                                          \
        int32_t got_[16];                                                                          \
        int k_ = expand(rule, start, 9 * 60, got_, n_);                                            \
        CHECK_EQ(k_, n_);                                                                          \
        for (int i_ = 0; i_ < n_ && i_ < k_; i_++) {                                               \
            if (got_[i_] != want_[i_]) {                                                           \
                int y_, m_, d_;                                                                    \
                dt_civil_from_days(got_[i_], &y_, &m_, &d_);                                       \
                fprintf(stderr, "  %s: #%d got %04d-%02d-%02d\n", rule, i_, y_, m_, d_);           \
            }                                                                                      \
            CHECK_EQ(got_[i_], want_[i_]);                                                         \
        }                                                                                          \
    } while (0)

static void test_zones(void)
{
    tz_rule_t r;
    CHECK(tz_parse_posix("EST5EDT,M3.2.0,M11.1.0", &r));
    CHECK_EQ(r.std, -300);
    CHECK_EQ(r.dst, -240);
    CHECK(r.has_dst);
    /* 2026: DST from Sun Mar 8 02:00 EST (07:00 UTC) to Sun Nov 1 02:00 EDT (06:00 UTC). */
    CHECK_EQ(tz_offset(&r, utc(2026, 3, 8, 6, 59)), -300);
    CHECK_EQ(tz_offset(&r, utc(2026, 3, 8, 7, 0)), -240);
    CHECK_EQ(tz_offset(&r, utc(2026, 11, 1, 5, 59)), -240);
    CHECK_EQ(tz_offset(&r, utc(2026, 11, 1, 6, 0)), -300);
    /* Local to UTC: the skipped hour reads as standard time, the repeated one as the first. */
    CHECK_EQ(tz_rule_utc(&r, utc(2026, 7, 4, 12, 0)), utc(2026, 7, 4, 16, 0));
    CHECK_EQ(tz_rule_utc(&r, utc(2026, 3, 8, 2, 30)), utc(2026, 3, 8, 7, 30));
    CHECK_EQ(tz_rule_utc(&r, utc(2026, 11, 1, 1, 30)), utc(2026, 11, 1, 5, 30));
    CHECK_EQ(tz_rule_local(&r, utc(2026, 1, 1, 0, 0)), utc(2025, 12, 31, 19, 0));

    /* Southern hemisphere: daylight time spans the new year. */
    CHECK(tz_parse_posix("AEST-10AEDT,M10.1.0,M4.1.0/3", &r));
    CHECK_EQ(tz_offset(&r, utc(2026, 1, 15, 0, 0)), 660);
    CHECK_EQ(tz_offset(&r, utc(2026, 7, 15, 0, 0)), 600);
    CHECK_EQ(tz_offset(&r, utc(2026, 12, 31, 12, 0)), 660);

    /* Odd offsets, quoted names, changes past midnight. */
    CHECK(tz_parse_posix("<+0545>-5:45", &r));
    CHECK_EQ(r.std, 345);
    CHECK(!r.has_dst);
    CHECK(tz_parse_posix("NST3:30NDT,M3.2.0,M11.1.0", &r));
    CHECK_EQ(r.std, -210);
    CHECK_EQ(r.dst, -150);
    CHECK(tz_parse_posix("IST-2IDT,M3.4.4/26,M10.5.0", &r)); /* Fri after 4th Thu, 02:00 */
    CHECK_EQ(tz_offset(&r, utc(2026, 3, 26, 23, 59)), 120);
    CHECK_EQ(tz_offset(&r, utc(2026, 3, 27, 0, 0)), 180);
    CHECK(tz_parse_posix("<-04>4<-03>,M9.1.6/24,M4.1.6/24", &r));
    CHECK_EQ(tz_offset(&r, utc(2026, 1, 10, 12, 0)), -180);
    CHECK_EQ(tz_offset(&r, utc(2026, 6, 10, 12, 0)), -240);

    CHECK(!tz_parse_posix("", &r));
    CHECK(!tz_parse_posix("EST", &r));
    CHECK(!tz_parse_posix("EST5EDT,J60,J300", &r)); /* Julian days: not used by any zone */

    /* Every built-in zone parses, and its POSIX form reads back the same. */
    for (int i = 0; i < tz_zone_count; i++) {
        tz_rule_t a, b;
        char s[80];
        CHECK(tz_parse_posix(tz_zones[i].posix, &a));
        tz_format_posix(&a, s, sizeof(s));
        CHECK(tz_parse_posix(s, &b));
        CHECK(!memcmp(&a, &b, sizeof(a)));
        CHECK_EQ(tz_find(tz_zones[i].id), i);
    }
    CHECK(tz_find("US/Eastern") == tz_find("America/New_York"));
    CHECK_EQ(tz_find("Mars/Olympus_Mons"), -1);

    char o[16];
    tz_format_offset(-300, o, sizeof(o));
    CHECK(!strcmp(o, "UTC-5"));
    tz_format_offset(330, o, sizeof(o));
    CHECK(!strcmp(o, "UTC+5:30"));
    tz_format_offset(0, o, sizeof(o));
    CHECK(!strcmp(o, "UTC"));
}

static void test_rules(void)
{
    /* RFC 5545 section 3.8.5.3 examples (days only). */
    EXPECT_DAYS("FREQ=MONTHLY;INTERVAL=2;COUNT=10;BYDAY=1SU,-1SU", D(1997, 9, 7), D(1997, 9, 7),
                D(1997, 9, 28), D(1997, 11, 2), D(1997, 11, 30));
    EXPECT_DAYS("FREQ=MONTHLY;BYDAY=FR;BYMONTHDAY=13", D(1997, 9, 2), D(1998, 2, 13),
                D(1998, 3, 13), D(1998, 11, 13), D(1999, 8, 13), D(2000, 10, 13));
    EXPECT_DAYS("FREQ=YEARLY;BYWEEKNO=20;BYDAY=MO", D(1997, 5, 12), D(1997, 5, 12), D(1998, 5, 11),
                D(1999, 5, 17));
    EXPECT_DAYS("FREQ=YEARLY;BYYEARDAY=1,100,200", D(1997, 1, 1), D(1997, 1, 1), D(1997, 4, 10),
                D(1997, 7, 19), D(1998, 1, 1));
    EXPECT_DAYS("FREQ=YEARLY;INTERVAL=4;BYMONTH=11;BYDAY=TU;BYMONTHDAY=2,3,4,5,6,7,8",
                D(1996, 11, 5), D(1996, 11, 5), D(2000, 11, 7), D(2004, 11, 2));
    EXPECT_DAYS("FREQ=MONTHLY;BYDAY=TU,WE,TH;BYSETPOS=3", D(1997, 9, 4), D(1997, 9, 4),
                D(1997, 10, 7), D(1997, 11, 6));
    EXPECT_DAYS("FREQ=MONTHLY;BYMONTHDAY=-2", D(1997, 9, 28), D(1997, 9, 29), D(1997, 10, 30),
                D(1997, 11, 29));
    EXPECT_DAYS("FREQ=YEARLY;BYDAY=20MO", D(1997, 5, 19), D(1997, 5, 19), D(1998, 5, 18),
                D(1999, 5, 17));
    EXPECT_DAYS("FREQ=YEARLY;BYMONTH=3;BYDAY=TH", D(1997, 3, 13), D(1997, 3, 13), D(1997, 3, 20),
                D(1997, 3, 27), D(1998, 3, 5));
    EXPECT_DAYS("FREQ=WEEKLY;INTERVAL=2;WKST=SU;BYDAY=TU,TH", D(1997, 9, 2), D(1997, 9, 2),
                D(1997, 9, 4), D(1997, 9, 16), D(1997, 9, 18));
    /* WKST changes which weeks count (RFC: MO gives Aug 5, 10, 19, 24; SU gives 5, 17, 19, 31). */
    EXPECT_DAYS("FREQ=WEEKLY;INTERVAL=2;BYDAY=TU,SU;WKST=MO", D(1997, 8, 5), D(1997, 8, 5),
                D(1997, 8, 10), D(1997, 8, 19), D(1997, 8, 24));
    EXPECT_DAYS("FREQ=WEEKLY;INTERVAL=2;BYDAY=TU,SU;WKST=SU", D(1997, 8, 5), D(1997, 8, 5),
                D(1997, 8, 17), D(1997, 8, 19), D(1997, 8, 31));

    /* Everyday cases. */
    EXPECT_DAYS("FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1", D(2026, 11, 1), D(2026, 11, 30),
                D(2026, 12, 31), D(2027, 1, 29));
    EXPECT_DAYS("FREQ=YEARLY;BYMONTH=11;BYDAY=4TH", D(2026, 11, 26), D(2026, 11, 26),
                D(2027, 11, 25));
    EXPECT_DAYS("FREQ=MONTHLY;BYMONTHDAY=31", D(2026, 1, 31), D(2026, 1, 31), D(2026, 3, 31),
                D(2026, 5, 31), D(2026, 7, 31));
    EXPECT_DAYS("FREQ=DAILY;BYMONTH=1", D(2026, 12, 30), D(2027, 1, 1), D(2027, 1, 2));
    EXPECT_DAYS("FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=29", D(2025, 1, 1), D(2028, 2, 29),
                D(2032, 2, 29));
    /* Every 36 hours from 09:00: days 0, 1 (21:00), 3, 4, 6. */
    EXPECT_DAYS("FREQ=HOURLY;INTERVAL=36", D(2026, 11, 1), D(2026, 11, 1), D(2026, 11, 2),
                D(2026, 11, 4), D(2026, 11, 5), D(2026, 11, 7));

    dbk_rule_t r;
    char until[32];
    CHECK(dbk_rule_parse("freq=weekly;until=20261231T235959Z;byday=mo", &r, until, sizeof(until)));
    CHECK(!strcmp(until, "20261231T235959Z"));
    CHECK(dbk_rule_parse("FREQ=DAILY;COUNT=5", &r, until, sizeof(until)));
    CHECK_EQ(r.count, 5);
    CHECK(!dbk_rule_parse("FREQ=WEEKLY;BYWEEKNO=1", &r, until, sizeof(until)));
    CHECK(!dbk_rule_parse("RSCALE=CHINESE;FREQ=YEARLY", &r, until, sizeof(until)));
    CHECK(!dbk_rule_parse("FREQ=MONTHLY;COUNT=2;UNTIL=20270101", &r, until, sizeof(until)));
    CHECK(!dbk_rule_parse("FREQ=YEARLY;BYDAY=1MO,2MO,3MO,4MO,5MO,6MO,7MO,8MO,9MO", &r, until,
                          sizeof(until)));
    CHECK(!dbk_rule_parse("INTERVAL=2", &r, until, sizeof(until)));
    CHECK(!dbk_rule_parse("FREQ=MONTHLY;BYMONTHDAY=32", &r, until, sizeof(until)));
    /* A rule with no dates ends the search instead of running forever. */
    CHECK(dbk_rule_parse("FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=30", &r, until, sizeof(until)));
    CHECK_EQ(dbk_rule_next(&r, D(2026, 1, 1), 0, D(2026, 1, 1), D(2030, 1, 1)), INT32_MIN);

    char s[40];
    CHECK(dbk_rule_parse("FREQ=MONTHLY;INTERVAL=3;BYDAY=2WE", &r, until, sizeof(until)));
    dbk_rule_describe(&r, s, sizeof(s));
    CHECK(!strcmp(s, "Every 3 months (custom)"));
}

int main(void)
{
    test_zones();
    test_rules();
    TEST_MAIN_END();
}
