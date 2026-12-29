/* test_datebook.c — Date Book storage: iCalendar parsing, repeat rules, alarms, and
 * saving that keeps what the device does not understand. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "apps/datebook/dbk_db.h"
#include "os/alertsnd.h"
#include "apps/datebook/dbk_sub.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/recid.h"
#include "os/tz.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

static int save_checked(void);

static int find_summary(const char *summary)
{
    for (int i = 0; i < dbk_db_count(); i++) {
        if (!strcmp(dbk_db_text(i, DBK_T_SUMMARY), summary)) {
            return i;
        }
    }
    return -1;
}

/* Stable IDs and change times (os/recid.h). */
static void test_ids(void)
{
    static const char *file = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
                              "BEGIN:VEVENT\r\nUID:keep-1\r\nDTSTAMP:20261101T120000Z\r\n"
                              "DTSTART;VALUE=DATE:20261201\r\nSUMMARY:Has id\r\nEND:VEVENT\r\n"
                              "BEGIN:VEVENT\r\nDTSTART;VALUE=DATE:20261202\r\nSUMMARY:No id\r\n"
                              "X-KEEP:yes\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    static char out[2048], want[256];
    CHECK_EQ(fs_write_file(DBK_FILE, file, (int)strlen(file)), 0);
    CHECK_EQ(dbk_db_load(), 2);
    int no_id = find_summary("No id");
    char uid[RECID_MAX];
    snprintf(uid, sizeof(uid), "%s", dbk_db_text(no_id, DBK_T_UID));
    CHECK_EQ(strlen(uid), RECID_LEN);
    /* Saved: the event without an ID gets one UID line after BEGIN, the rest as it was;
     * the other event byte for byte. */
    CHECK_EQ(save_checked(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    snprintf(want, sizeof(want),
             "BEGIN:VEVENT\r\nUID:%s\r\nDTSTART;VALUE=DATE:20261202\r\nSUMMARY:No id\r\n"
             "X-KEEP:yes\r\nEND:VEVENT\r\n",
             uid);
    CHECK(strstr(out, want));
    CHECK(strstr(out, "BEGIN:VEVENT\r\nUID:keep-1\r\nDTSTAMP:20261101T120000Z\r\n"
                      "DTSTART;VALUE=DATE:20261201\r\nSUMMARY:Has id\r\nEND:VEVENT\r\n"));
    CHECK(strstr(out, "LAST-MODIFIED") == NULL);
    CHECK(!strcmp(dbk_db_text(find_summary("No id"), DBK_T_UID), uid)); /* kept */

    /* A changed event keeps its UID and gets LAST-MODIFIED once the clock is set. */
    g_fake_rtc = 1795534200; /* 2026-11-24 15:30:00 UTC */
    CHECK(dbk_db_set_text(find_summary("Has id"), "Changed", ""));
    CHECK_EQ(save_checked(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(strstr(out, "UID:keep-1\r\nDTSTAMP:20261124T153000Z\r\n"));
    const char *lm = strstr(out, "LAST-MODIFIED:20261124T153000Z\r\n");
    CHECK(lm && strstr(lm + 1, "LAST-MODIFIED") == NULL);
    CHECK(!strcmp(dbk_db_text(find_summary("Changed"), DBK_T_UID), "keep-1"));
    g_fake_rtc = 0;

    /* New events get a random UUID. */
    dbk_event_t x;
    memset(&x, 0, sizeof(x));
    x.day = dt_days_from_civil(2026, 12, 3);
    x.until = DBK_FOREVER;
    x.start = DBK_UNTIMED;
    x.alarm = DBK_NO_ALARM;
    x.span = 1;
    x.interval = 1;
    int nw = dbk_db_add(&x, "New one", "");
    CHECK(nw >= 0);
    const char *nu = dbk_db_text(nw, DBK_T_UID);
    CHECK_EQ(strlen(nu), RECID_LEN);
    CHECK(nu[8] == '-' && nu[14] == '4');
}

#define D(y, m, d) dt_days_from_civil(y, m, d)

/*
 * Saves, then checks the index the save left in memory: every event (fields, dates, rule,
 * texts) must be what a fresh read of the new file gives, and saving again without a
 * change must write the same bytes (calendar lines and offsets right).
 */
#define MAX_CHECK 64
static struct {
    dbk_event_t e;
    dbk_rule_t rule;
    int32_t dates[64];
    char text[DBK_T_COUNT][300];
} s_snap[MAX_CHECK];

static int save_checked(void)
{
    int rc = dbk_db_save();
    if (rc != 0) {
        return rc;
    }
    static char a[16384], b[16384];
    int na = fs_read_file(DBK_FILE, a, sizeof(a));
    int n = dbk_db_count();
    CHECK(n <= MAX_CHECK);
    for (int i = 0; i < n && i < MAX_CHECK; i++) {
        const dbk_event_t *e = dbk_db_get(i);
        s_snap[i].e = *e;
        if (e->rule) {
            s_snap[i].rule = *e->rule;
        }
        int tot = e->ex_n + e->hid_n + e->rd_n;
        CHECK(tot <= 64);
        for (int t = 0; t < DBK_T_COUNT; t++) {
            snprintf(s_snap[i].text[t], sizeof(s_snap[i].text[t]), "%s", dbk_db_text(i, t));
        }
    }
    CHECK_EQ(dbk_db_save(), 0); /* nothing changed: copied as it is */
    int nb = fs_read_file(DBK_FILE, b, sizeof(b));
    CHECK(na > 0 && na == nb && !memcmp(a, b, (size_t)na));
    hal_fs_remove(FS_DATA_DIR "/.index/datebook.idx");
    CHECK_EQ(dbk_db_load(), n);
    for (int i = 0; i < n && i < MAX_CHECK; i++) {
        const dbk_event_t *e = dbk_db_get(i), *o = &s_snap[i].e;
        if (memcmp(e, o, offsetof(dbk_event_t, flags)) || e->zone != o->zone) {
            printf("event %d (%s): file day %d until %d start %d end %d alarm %d span %d freq %d "
                   "int %d wd %x mw %d zone %d\n  memory day %d until %d start %d end %d alarm %d "
                   "span %d freq %d int %d wd %x mw %d zone %d\n",
                   i, s_snap[i].text[1], e->day, e->until, e->start, e->end, e->alarm, e->span,
                   e->freq, e->interval, e->wdays, e->mweek, e->zone, o->day, o->until, o->start,
                   o->end, o->alarm, o->span, o->freq, o->interval, o->wdays, o->mweek, o->zone);
        }
        CHECK(e->day == o->day && e->until == o->until && e->start == o->start &&
              e->end == o->end && e->alarm == o->alarm && e->span == o->span);
        CHECK(e->freq == o->freq && e->interval == o->interval && e->wdays == o->wdays &&
              e->mweek == o->mweek && e->zone == o->zone);
        if (e->flags != o->flags) {
            printf("event %d (%s): flags %02x, in memory %02x\n", i, s_snap[i].text[1], e->flags,
                   o->flags);
        }
        CHECK_EQ(e->flags, o->flags);
        CHECK(e->hid_n == o->hid_n && e->rd_n == o->rd_n && e->ex_n == o->ex_n);
        CHECK(e->raw_off == o->raw_off && e->raw_len == o->raw_len &&
              e->begin_len == o->begin_len && e->uid_hash == o->uid_hash);
        CHECK(!e->rule == !o->rule);
        if (e->rule && o->rule) {
            CHECK(!memcmp(e->rule, &s_snap[i].rule, sizeof(dbk_rule_t)));
        }
        for (int t = 0; t < DBK_T_COUNT; t++) {
            CHECK(!strcmp(dbk_db_text(i, t), s_snap[i].text[t]));
        }
    }
    return 0;
}

static int find(const char *summary)
{
    for (int i = 0; i < dbk_db_count(); i++) {
        if (!strcmp(dbk_db_text(i, DBK_T_SUMMARY), summary)) {
            return i;
        }
    }
    return -1;
}

static const char *s_file = "BEGIN:VCALENDAR\r\n"
                            "VERSION:2.0\r\n"
                            "PRODID:-//Example//Desk Calendar//EN\r\n"
                            "X-WR-CALNAME:Work\r\n"
                            "BEGIN:VTIMEZONE\r\n"
                            "TZID:Europe/Berlin\r\n"
                            "END:VTIMEZONE\r\n"
                            "BEGIN:VEVENT\r\n"
                            "UID:a1@example\r\n"
                            "DTSTAMP:20261101T120000Z\r\n"
                            "DTSTART;TZID=Europe/Berlin:20261120T090000\r\n"
                            "DTEND;TZID=Europe/Berlin:20261120T103000\r\n"
                            "SUMMARY:Design review\\, part 2\r\n"
                            "LOCATION:Room 4\r\n"
                            "DESCRIPTION:Bring the\\nenclosure samples\r\n"
                            "BEGIN:VALARM\r\n"
                            "ACTION:DISPLAY\r\n"
                            "TRIGGER:-PT15M\r\n"
                            "END:VALARM\r\n"
                            "END:VEVENT\r\n"
                            "BEGIN:VEVENT\r\n"
                            "UID:a2@example\r\n"
                            "DTSTART;VALUE=DATE:20261123\r\n"
                            "DTEND;VALUE=DATE:20261126\r\n"
                            "SUMMARY:Trade show\r\n"
                            "END:VEVENT\r\n"
                            "BEGIN:VEVENT\r\n"
                            "UID:a3@example\r\n"
                            "DTSTART:20261102T080000\r\n"
                            "DURATION:PT30M\r\n"
                            "RRULE:FREQ=WEEKLY;BYDAY=MO,WE;COUNT=6\r\n"
                            "EXDATE:20261104T080000\r\n"
                            "SUMMARY:Stand-up\r\n"
                            "BEGIN:VALARM\r\n"
                            "TRIGGER;RELATED=END:PT0S\r\n"
                            "ACTION:AUDIO\r\n"
                            "END:VALARM\r\n"
                            "END:VEVENT\r\n"
                            "BEGIN:VTODO\r\n"
                            "SUMMARY:not an event\r\n"
                            "END:VTODO\r\n"
                            "BEGIN:VEVENT\r\n"
                            "UID:a4@example\r\n"
                            "DTSTART;VALUE=DATE:20240229\r\n"
                            "RRULE:FREQ=YEARLY\r\n"
                            "SUMMARY:Leap day\r\n"
                            "END:VEVENT\r\n"
                            "BEGIN:VEVENT\r\n"
                            "UID:a5@example\r\n"
                            "DTSTART:20261110T183000Z\r\n"
                            "DTEND:20261110T193000Z\r\n"
                            "RRULE:FREQ=MONTHLY;BYDAY=-1TU;UNTIL=20270301\r\n"
                            "SUMMARY:Club night\r\n"
                            "END:VEVENT\r\n"
                            "BEGIN:VEVENT\r\n"
                            "UID:a6@example\r\n"
                            "DTSTART:20261105T120000\r\n"
                            "RRULE:FREQ=MONTHLY;BYSETPOS=1;BYDAY=TH\r\n"
                            "SUMMARY:Odd rule\r\n"
                            "END:VEVENT\r\n"
                            "END:VCALENDAR\r\n";

static const char *s_zoned = "BEGIN:VCALENDAR\r\n"
                             "VERSION:2.0\r\n"
                             "BEGIN:VEVENT\r\n"
                             "UID:z1\r\n"
                             "DTSTART;TZID=\"Eastern Standard Time\":20261117T090000\r\n"
                             "DTEND;TZID=\"Eastern Standard Time\":20261117T100000\r\n"
                             "RRULE:FREQ=WEEKLY;BYDAY=TU;UNTIL=20261222T140000Z\r\n"
                             "EXDATE;TZID=\"Eastern Standard Time\":20261201T090000\r\n"
                             "RDATE;TZID=\"Eastern Standard Time\":20261119T090000\r\n"
                             "SUMMARY:NY call\r\n"
                             "BEGIN:VALARM\r\n"
                             "ACTION:DISPLAY\r\n"
                             "TRIGGER:-PT10M\r\n"
                             "END:VALARM\r\n"
                             "END:VEVENT\r\n"
                             "BEGIN:VEVENT\r\n"
                             "UID:z1\r\n"
                             "RECURRENCE-ID;TZID=\"Eastern Standard Time\":20261124T090000\r\n"
                             "DTSTART;TZID=\"Eastern Standard Time\":20261124T113000\r\n"
                             "DTEND;TZID=\"Eastern Standard Time\":20261124T123000\r\n"
                             "SUMMARY:NY call (moved)\r\n"
                             "END:VEVENT\r\n"
                             "BEGIN:VEVENT\r\n"
                             "UID:z2\r\n"
                             "DTSTART;TZID=America/New_York:20270302T090000\r\n"
                             "DURATION:PT1H\r\n"
                             "RRULE:FREQ=WEEKLY;COUNT=5\r\n"
                             "SUMMARY:Spring call\r\n"
                             "END:VEVENT\r\n"
                             "BEGIN:VTIMEZONE\r\n"
                             "TZID:Eastern Standard Time\r\n"
                             "BEGIN:STANDARD\r\n"
                             "DTSTART:16010101T020000\r\n"
                             "TZOFFSETFROM:-0400\r\n"
                             "TZOFFSETTO:-0500\r\n"
                             "RRULE:FREQ=YEARLY;BYDAY=1SU;BYMONTH=11\r\n"
                             "END:STANDARD\r\n"
                             "BEGIN:DAYLIGHT\r\n"
                             "DTSTART:16010101T020000\r\n"
                             "TZOFFSETFROM:-0500\r\n"
                             "TZOFFSETTO:-0400\r\n"
                             "RRULE:FREQ=YEARLY;BYDAY=2SU;BYMONTH=3\r\n"
                             "END:DAYLIGHT\r\n"
                             "END:VTIMEZONE\r\n"
                             "END:VCALENDAR\r\n";

static int16_t local_start(int ev, int32_t day)
{
    int16_t st = -2;
    if (!dbk_occurs(dbk_db_get(ev), NULL, day, &st, NULL)) {
        return -3;
    }
    return st;
}

/* Time zones, RDATE, moved dates, and VTIMEZONEs written for the device's zone. */
static void test_zones(void)
{
    static char out[8192];
    int16_t idx[16], st[16];
    tz_set_device(tz_find("Europe/Berlin"));
    CHECK_EQ(fs_write_file(DBK_FILE, s_zoned, (int)strlen(s_zoned)), 0);
    CHECK_EQ(dbk_db_load(), 3);
    CHECK(dbk_db_writable());
    int ny = find("NY call"), mv = find("NY call (moved)"), sp = find("Spring call");
    dbk_event_t *e = dbk_db_get(ny);
    CHECK(e->zone >= 2);
    CHECK(!strcmp(dbk_zone_name(e), "Eastern Standard Time"));
    CHECK_EQ(e->start, 9 * 60); /* kept in its own zone */
    CHECK_EQ(e->until, D(2026, 12, 22));
    /* 9:00 New York is 15:00 in Berlin (the VTIMEZONE comes after the events). */
    int n = dbk_db_day(D(2026, 11, 17), idx, st, 16);
    CHECK_EQ(n, 1);
    CHECK_EQ(st[0], 15 * 60);
    n = dbk_db_day(D(2026, 11, 19), idx, st, 16); /* RDATE (a Thursday) */
    CHECK(n == 1 && idx[0] == ny && st[0] == 15 * 60);
    CHECK_EQ(dbk_db_day(D(2026, 12, 1), idx, NULL, 16), 0); /* EXDATE */
    CHECK_EQ(dbk_db_day(D(2026, 12, 22), idx, NULL, 16), 1);
    CHECK_EQ(dbk_db_day(D(2026, 12, 29), idx, NULL, 16), 0); /* after UNTIL */
    /* Nov 24 moved to 11:30 New York: only the moved one shows, at 17:30. */
    n = dbk_db_day(D(2026, 11, 24), idx, st, 16);
    CHECK_EQ(n, 1);
    CHECK_EQ(idx[0], mv);
    CHECK_EQ(st[0], 17 * 60 + 30);
    CHECK(dbk_db_get(mv)->flags & DBK_F_MOVED);

    /* The US changes clocks two weeks before Europe: 15:00, then 14:00, then 15:00. */
    CHECK(!strcmp(dbk_zone_name(dbk_db_get(sp)), "America/New_York"));
    CHECK_EQ(local_start(sp, D(2027, 3, 9)), 15 * 60);
    CHECK_EQ(local_start(sp, D(2027, 3, 16)), 14 * 60);
    CHECK_EQ(local_start(sp, D(2027, 3, 23)), 14 * 60);
    CHECK_EQ(local_start(sp, D(2027, 3, 30)), 15 * 60);
    CHECK_EQ(dbk_db_get(sp)->until, D(2027, 3, 30)); /* COUNT=5 */

    /* Alarms skip the moved date and the excluded one; the label is in Berlin time. */
    int64_t now = (int64_t)D(2026, 11, 24) * 86400; /* 00:00 UTC */
    int64_t want = (int64_t)D(2026, 12, 8) * 86400 + 13 * 3600 + 50 * 60;
    CHECK_EQ(dbk_next_alarm(dbk_db_get(ny), NULL, now) > 0, 1);
    char label[40];
    CHECK_EQ(dbk_scan_next_alarm(now, label, sizeof(label)), want);
    CHECK(!strcmp(label, "NY call\n3:00 pm"));

    /* Editing in local time keeps the event's zone. */
    dbk_event_t w = *dbk_db_get(sp);
    dbk_to_local(&w);
    CHECK_EQ(w.start, 15 * 60);
    w.start = 16 * 60; /* 16:00 Berlin = 10:00 New York */
    w.end = 17 * 60;
    dbk_from_local(&w);
    CHECK_EQ(w.start, 10 * 60);
    CHECK_EQ(w.day, D(2027, 3, 2));
    *dbk_db_get(sp) = w;
    CHECK(dbk_db_set_text(sp, "Spring call", ""));

    /* A new event gets the device's zone; both built-in zones get a VTIMEZONE. */
    dbk_event_t x;
    memset(&x, 0, sizeof(x));
    x.day = D(2026, 11, 30);
    x.start = 8 * 60;
    x.end = 9 * 60;
    x.alarm = DBK_NO_ALARM;
    x.span = 1;
    x.until = DBK_FOREVER;
    CHECK(dbk_db_add(&x, "Local", "") >= 0);
    CHECK_EQ(save_checked(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(strstr(out, "DTSTART;TZID=America/New_York:20270302T100000\r\n"
                      "DTEND;TZID=America/New_York:20270302T110000\r\n"));
    CHECK(strstr(out, "RRULE:FREQ=WEEKLY;COUNT=5\r\n"));
    CHECK(strstr(out, "DTSTART;TZID=Europe/Berlin:20261130T080000\r\n"));
    CHECK(strstr(out, "BEGIN:VTIMEZONE\r\nTZID:America/New_York\r\n"
                      "BEGIN:DAYLIGHT\r\nDTSTART:19700308T020000\r\nTZOFFSETFROM:-0500\r\n"
                      "TZOFFSETTO:-0400\r\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\r\n"
                      "END:DAYLIGHT\r\nBEGIN:STANDARD\r\nDTSTART:19701101T020000\r\n"
                      "TZOFFSETFROM:-0400\r\nTZOFFSETTO:-0500\r\n"
                      "RRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=1SU\r\nEND:STANDARD\r\n"
                      "END:VTIMEZONE\r\n"));
    CHECK(strstr(out, "TZID:Europe/Berlin\r\nBEGIN:DAYLIGHT\r\nDTSTART:19700329T020000\r\n"));
    CHECK(strstr(out, "RRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU\r\n"));
    CHECK(strstr(out, "TZID:Eastern Standard Time\r\nBEGIN:STANDARD\r\n")); /* kept as is */
    CHECK(strstr(out, "RECURRENCE-ID;TZID=\"Eastern Standard Time\":20261124T090000\r\n"));
    /* Reloaded: the zones now come from the file, with the same results. */
    CHECK_EQ(dbk_db_count(), 4);
    sp = find("Spring call");
    CHECK_EQ(local_start(sp, D(2027, 3, 16)), 15 * 60);
    CHECK_EQ(local_start(sp, D(2027, 3, 30)), 16 * 60);
    /* Saving again adds no second VTIMEZONE. */
    CHECK(dbk_db_set_text(find("Local"), "Local 2", ""));
    CHECK_EQ(save_checked(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    const char *first = strstr(out, "TZID:Europe/Berlin\r\nBEGIN");
    CHECK(first && !strstr(first + 1, "TZID:Europe/Berlin\r\nBEGIN"));

    /* Moving the device: floating times stay, zoned ones follow. */
    tz_set_device(tz_find("America/New_York"));
    CHECK_EQ(local_start(sp, D(2027, 3, 16)), 10 * 60);
    CHECK_EQ(local_start(find("Local 2"), D(2026, 11, 30)), 2 * 60);

    /* Deleting a moved date leaves its place in the series empty, also once reloaded. */
    tz_set_device(tz_find("Europe/Berlin"));
    static char before[4096];
    int blen = fs_read_file(DBK_FILE, before, sizeof(before));
    dbk_db_remove(find("NY call (moved)"));
    for (int pass = 0; pass < 2; pass++) {
        CHECK_EQ(find("NY call (moved)"), -1);
        CHECK_EQ(dbk_db_day(D(2026, 11, 24), idx, st, 16), 0);
        CHECK_EQ(dbk_db_day(D(2026, 12, 1), idx, st, 16), 0);
        CHECK_EQ(dbk_db_day(D(2026, 12, 8), idx, st, 16), 1);
        CHECK_EQ(dbk_db_day(D(2026, 11, 19), idx, st, 16), 1); /* its RDATE */
        if (!pass) {
            CHECK_EQ(save_checked(), 0);
            CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
            CHECK(strstr(out, "EXDATE;TZID=Eastern Standard Time:20261201T090000,20261124T090000\r\n"));
            CHECK(!strstr(out, "RECURRENCE-ID"));
            CHECK_EQ(dbk_db_load(), 3);
        }
    }
    CHECK_EQ(fs_write_file(DBK_FILE, before, blen), 0);
    CHECK_EQ(dbk_db_load(), 4);
    tz_set_device(tz_find("America/New_York"));

    /* Deleting a series removes its moved dates. */
    dbk_db_remove(find("NY call"));
    CHECK_EQ(find("NY call (moved)"), -1);

    /* A change "the Friday after the 4th Thursday at 02:00" survives the round trip:
     * in 2024 that is Mar 29, while the 4th Friday would be Mar 22. */
    tz_set_device(tz_find("Asia/Jerusalem"));
    hal_fs_remove(DBK_FILE);
    CHECK_EQ(dbk_db_load(), 0);
    x.day = D(2024, 3, 25);
    x.start = 4 * 60;
    x.end = 5 * 60;
    CHECK_EQ(dbk_db_add(&x, "Check", ""), 0);
    CHECK_EQ(save_checked(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(strstr(out, "RRULE:FREQ=YEARLY;BYMONTH=3;BYMONTHDAY=23,24,25,26,27,28,29;BYDAY=FR\r\n"));
    tz_set_device(0); /* UTC */
    CHECK_EQ(dbk_db_load(), 1);
    CHECK_EQ(local_start(0, D(2024, 3, 25)), 2 * 60); /* still standard time, UTC+2 */
    tz_set_device(tz_find("Europe/Berlin"));
}

static int count(const char *hay, const char *needle)
{
    int n = 0;
    for (const char *p = hay; (p = strstr(p, needle)) != NULL; p++) {
        n++;
    }
    return n;
}

/* Beaming: one event as a calendar (with its zone); importing adds it to the file. */
static void test_beam(void)
{
    CHECK_EQ(fs_write_file(DBK_FILE, s_file, (int)strlen(s_file)), 0);
    dbk_db_load();
    int before = dbk_db_count();
    int i = find("Design review, part 2");
    CHECK(i >= 0);
    static char ev[4096], out[16384];
    int n = dbk_db_export(i, ev, sizeof(ev) - 1);
    CHECK(n > 0);
    ev[n] = '\0';
    CHECK(!strncmp(ev, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n", 30));
    CHECK(strstr(ev, "BEGIN:VTIMEZONE\r\nTZID:Europe/Berlin\r\n"));
    CHECK(strstr(ev, "UID:a1@example\r\n") && strstr(ev, "TRIGGER:-PT15M\r\n"));
    CHECK(strstr(ev, "Trade show") == NULL);
    CHECK(!strcmp(ev + n - 15, "END:VCALENDAR\r\n"));
    CHECK_EQ(dbk_db_export(i, ev, 60), -1);

    /* Into the same file: a new UID, and the zone is not added twice. */
    n = dbk_db_export(i, ev, sizeof(ev) - 1);
    char uid[96];
    CHECK_EQ(dbk_db_import(ev, n, uid, sizeof(uid)), 0);
    CHECK(!strncmp(uid, "a1@example-beam", 15));
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK_EQ(count(out, "BEGIN:VTIMEZONE"), 1);
    CHECK_EQ(count(out, "END:VCALENDAR"), 1);
    CHECK(strstr(out, "X-WR-CALNAME:Work\r\n")); /* the rest of the file is kept */
    CHECK_EQ(dbk_db_load(), before + 1);
    int found = -1;
    for (int k = 0; k < dbk_db_count(); k++) {
        if (!strcmp(dbk_db_text(k, DBK_T_UID), uid)) {
            found = k;
        }
    }
    CHECK(found >= 0);
    CHECK(!strcmp(dbk_db_text(found, DBK_T_SUMMARY), "Design review, part 2"));

    /* No file yet: a whole calendar is written. */
    hal_fs_remove(DBK_FILE);
    CHECK_EQ(dbk_db_import(ev, n, uid, sizeof(uid)), 0);
    CHECK(!strcmp(uid, "a1@example"));
    CHECK_EQ(dbk_db_load(), 1);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK_EQ(count(out, "BEGIN:VTIMEZONE"), 1);
    CHECK(dbk_db_writable());

    CHECK_EQ(dbk_db_import("BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n", 32, NULL, 0),
             HAL_FS_EINVAL); /* no event */
    CHECK_EQ(dbk_db_import("hello", 5, NULL, 0), HAL_FS_EINVAL);
}

/* Calendar subscriptions (dbk_sub.c): addresses, the list file, the dates file read with
 * Date Book's parser, and what the views read. */
static size_t s_heap0; /* the app heap before dbk_db_init took it */

static void test_subs(void)
{
    dbk_db_close();
    os_app_heap_release(s_heap0); /* as Date Book does: the store gives its memory up */
    extern int64_t g_fake_rtc;
    g_fake_rtc = (int64_t)D(2026, 12, 17) * 86400 + 9 * 3600; /* the fake clock */
    char u[DBK_SUB_URL_MAX];
    CHECK(dbk_sub_url("webcal://ex.test/cal.ics", u, sizeof(u)) && !strcmp(u, "https://ex.test/cal.ics"));
    CHECK(dbk_sub_url(" WEBCALS://ex.test/a ", u, sizeof(u)) && !strcmp(u, "https://ex.test/a"));
    CHECK(dbk_sub_url("http://ex.test/a", u, sizeof(u)) && !strcmp(u, "http://ex.test/a"));
    CHECK(!dbk_sub_url("ftp://ex.test/a", u, sizeof(u)));
    CHECK(!dbk_sub_url("https://", u, sizeof(u)));

    dbk_sub_t subs[2] = {{.id = 3, .shown = true, .every = 24, .name = "Town \"Events\"",
                          .url = "https://ex.test/t.ics"},
                         {.id = 5, .shown = false, .every = 0, .name = "Off", .url = "https://ex.test/o.ics"}};
    CHECK_EQ(dbk_sub_save(subs, 2), 0);
    dbk_sub_t back[DBK_SUB_MAX];
    CHECK_EQ(dbk_sub_list(back, DBK_SUB_MAX), 2);
    CHECK(!strcmp(back[0].name, "Town \"Events\"") && back[0].id == 3 && back[0].shown);
    CHECK(!back[1].shown && back[1].every == 0);
    CHECK(dbk_sub_due(&back[0], 1000) && !dbk_sub_due(&back[1], 1000));

    const char *cal = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nX-WR-CALNAME:Town\r\n"
                      "BEGIN:VEVENT\r\nUID:w@t\r\nDTSTART:20261120T080000\r\nDTEND:20261120T090000\r\n"
                      "RRULE:FREQ=WEEKLY\r\nSUMMARY:Market\r\nDESCRIPTION:Stalls\r\nEND:VEVENT\r\n"
                      "BEGIN:VEVENT\r\nUID:h@t\r\nDTSTART;VALUE=DATE:20261225\r\nSUMMARY:Holiday\r\n"
                      "END:VEVENT\r\nEND:VCALENDAR\r\n";
    char path[HAL_FS_PATH_MAX];
    fs_mkdirs(DBK_SUB_DIR);
    dbk_sub_ics_path(3, path, sizeof(path));
    CHECK_EQ(fs_write_file(path, cal, (int)strlen(cal)), 0);
    char name[32];
    CHECK(dbk_sub_file_name(3, name, sizeof(name)) && !strcmp(name, "Town"));
    CHECK(dbk_sub_stale(3));
    int n = dbk_sub_compile(3);
    CHECK(n > 50); /* a market a week for about 61 weeks, and the holiday */
    CHECK(!dbk_sub_stale(3));
    CHECK(dbk_sub_load() == n); /* the hidden one has no file and is skipped anyway */
    uint32_t refs[8];
    int32_t today = dt_day_of(tz_now());
    int32_t xmas = D(2026, 12, 25);
    if (xmas >= today - DBK_SUB_BACK && xmas <= today + DBK_SUB_AHEAD) {
        CHECK_EQ(dbk_sub_day(xmas, refs, 8), 2); /* a Friday: the market too, after (timed) */
        CHECK(!strcmp(dbk_sub_summary(refs[0]), "Holiday"));
        CHECK(!strcmp(dbk_sub_summary(refs[1]), "Market"));
        CHECK_EQ(dbk_sub_get(refs[0])->start, DBK_UNTIMED);
        CHECK(!strcmp(dbk_sub_cal_name(refs[0]), "Town \"Events\""));
    }
    int found = 0;
    for (int32_t d = today; d < today + 7; d++) {
        int k = dbk_sub_day(d, refs, 8);
        for (int j = 0; j < k; j++) {
            if (!strcmp(dbk_sub_summary(refs[j]), "Market")) {
                found++;
                CHECK_EQ(dbk_sub_get(refs[j])->start, 8 * 60);
                CHECK_EQ(dbk_sub_get(refs[j])->end, 9 * 60);
                CHECK(!strcmp(dbk_sub_note(refs[j]), "Stalls"));
            }
        }
    }
    CHECK_EQ(found, 1); /* once a week */
    dbk_sub_forget(3);
    CHECK(dbk_sub_stale(3));
    os_app_heap_release(s_heap0);
    CHECK(dbk_db_init());
    CHECK_EQ(dbk_db_load(), dbk_db_count()); /* back to datebook.ics */
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    cfg_set_str("clock.tz", "Europe/Berlin"); /* UTC+1 in November */
    tz_init();
    s_heap0 = os_app_heap_mark();
    CHECK(dbk_db_init());
    fs_mkdirs(FS_DATA_DIR);

    CHECK_EQ(dbk_db_load(), 0);
    CHECK(dbk_db_writable());

    CHECK_EQ(fs_write_file(DBK_FILE, s_file, (int)strlen(s_file)), 0);
    CHECK_EQ(dbk_db_load(), 6);
    CHECK(dbk_db_writable());

    /* Timed event with alarm and note. */
    int rv = find("Design review, part 2");
    CHECK(rv == 0);
    dbk_event_t *e = dbk_db_get(rv);
    CHECK_EQ(e->day, D(2026, 11, 20));
    CHECK_EQ(e->start, 9 * 60);
    CHECK_EQ(e->end, 10 * 60 + 30);
    CHECK_EQ(e->alarm, 15);
    CHECK(!strcmp(dbk_db_text(rv, DBK_T_NOTE), "Bring the\nenclosure samples"));
    CHECK(!strcmp(dbk_db_text(rv, DBK_T_UID), "a1@example"));

    /* Untimed, three days. */
    int ts = find("Trade show");
    e = dbk_db_get(ts);
    CHECK_EQ(e->start, DBK_UNTIMED);
    CHECK_EQ(e->span, 3);
    CHECK(!dbk_on_day(e, NULL, D(2026, 11, 22)));
    CHECK(dbk_on_day(e, NULL, D(2026, 11, 25)));
    CHECK(!dbk_on_day(e, NULL, D(2026, 11, 26)));

    /* Weekly Mon/Wed, 6 times, one left out; RELATED=END alarm is not ours (kept). */
    int su = find("Stand-up");
    e = dbk_db_get(su);
    CHECK_EQ(e->freq, DBK_WEEKLY);
    CHECK_EQ(e->end, 8 * 60 + 30);
    CHECK_EQ(e->alarm, DBK_NO_ALARM);
    CHECK_EQ(e->until, D(2026, 11, 18)); /* 2, 4, 9, 11, 16, 18 Nov */
    int16_t idx[16];
    int n = dbk_db_day(D(2026, 11, 2), idx, NULL, 16);
    CHECK(n == 1 && idx[0] == su);
    CHECK_EQ(dbk_db_day(D(2026, 11, 4), idx, NULL, 16), 0); /* excluded */
    CHECK_EQ(dbk_db_day(D(2026, 11, 3), idx, NULL, 16), 0);

    /* Yearly on Feb 29: leap years only. */
    int ld = find("Leap day");
    e = dbk_db_get(ld);
    CHECK_EQ(dbk_next_start(e, D(2025, 1, 1)), D(2028, 2, 29));
    CHECK(!dbk_starts_on(e, D(2027, 2, 28)));

    /* UTC times keep UTC, shown in local time; last Tuesday of the month. */
    int cn = find("Club night");
    e = dbk_db_get(cn);
    CHECK_EQ(e->zone, DBK_ZONE_UTC);
    CHECK_EQ(e->start, 18 * 60 + 30);
    int16_t st;
    CHECK(dbk_occurs(e, NULL, D(2026, 11, 24), &st, NULL));
    CHECK_EQ(st, 19 * 60 + 30);
    CHECK_EQ(e->mweek, -1);
    CHECK(dbk_starts_on(e, D(2026, 11, 24)));
    CHECK(dbk_starts_on(e, D(2026, 12, 29)));
    CHECK(!dbk_starts_on(e, D(2026, 12, 22)));
    CHECK_EQ(dbk_next_start(e, D(2027, 2, 24)), DBK_NO_DAY); /* last Tue Feb 2027 = 23rd */

    /* A rule the form cannot edit: shown in full (first Thursday of each month). */
    int od = find("Odd rule");
    e = dbk_db_get(od);
    CHECK(e->flags & DBK_F_CUSTOM);
    CHECK(e->rule != NULL);
    CHECK(dbk_starts_on(e, D(2026, 11, 5)));
    CHECK(dbk_starts_on(e, D(2026, 12, 3)));
    CHECK(!dbk_starts_on(e, D(2026, 12, 10)));
    CHECK_EQ(dbk_next_start(e, D(2026, 12, 4)), D(2027, 1, 7));
    char rt[32];
    dbk_rule_text(e, rt, sizeof(rt));
    CHECK(!strcmp(rt, "Monthly (custom)"));

    /* Day listing: untimed first, then by time. */
    dbk_event_t x;
    memset(&x, 0, sizeof(x));
    x.day = D(2026, 11, 24);
    x.start = 7 * 60;
    x.end = 8 * 60;
    x.alarm = 5;
    x.span = 1;
    x.interval = 1;
    x.until = DBK_FOREVER;
    int nw = dbk_db_add(&x, "Breakfast", "");
    CHECK_EQ(nw, 6);
    n = dbk_db_day(D(2026, 11, 24), idx, NULL, 16);
    CHECK_EQ(n, 3);
    CHECK(idx[0] == ts && idx[1] == nw && idx[2] == cn);

    /* Alarms: the earliest after now, across events. */
    int64_t now = tz_utc(dt_to_secs(&(dt_t){.year = 2026, .month = 11, .day = 20, .hour = 8}));
    CHECK_EQ(dbk_next_alarm(dbk_db_get(rv), NULL, now), now + 45 * 60);
    CHECK_EQ(dbk_next_alarm(dbk_db_get(rv), NULL, now + 45 * 60), -1);

    /* Save: untouched events and calendar lines come back byte for byte. */
    dbk_db_exclude(su, D(2026, 11, 9));
    CHECK(dbk_db_set_text(rv, "Design review", "Bring samples"));
    dbk_db_get(rv)->start = 10 * 60;
    dbk_db_get(rv)->end = 11 * 60;
    dbk_db_remove(od);
    CHECK_EQ(save_checked(), 0);
    CHECK_EQ(dbk_db_count(), 6);

    static char out[8192];
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(!strncmp(out, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Example", 46));
    CHECK(strstr(out, "BEGIN:VTIMEZONE\r\nTZID:Europe/Berlin\r\nEND:VTIMEZONE\r\n") != NULL);
    CHECK(strstr(out, "BEGIN:VEVENT\r\nUID:a2@example\r\nDTSTART;VALUE=DATE:20261123\r\n"
                      "DTEND;VALUE=DATE:20261126\r\nSUMMARY:Trade show\r\nEND:VEVENT\r\n"));
    CHECK(strstr(out, "BEGIN:VTODO\r\nSUMMARY:not an event\r\nEND:VTODO\r\n"));
    CHECK(strstr(out, "Odd rule") == NULL);
    /* Changed: written from fields, unknown lines kept. */
    CHECK(strstr(out, "DTSTART;TZID=Europe/Berlin:20261120T100000\r\n"
                      "DTEND;TZID=Europe/Berlin:20261120T110000\r\n"
                      "SUMMARY:Design review\r\nDESCRIPTION:Bring samples\r\n"
                      "LOCATION:Room 4\r\nBEGIN:VALARM\r\n"));
    CHECK(strstr(out, "TRIGGER:-PT15M\r\n"));
    CHECK(strstr(out, "RRULE:FREQ=WEEKLY;BYDAY=MO,WE;COUNT=6\r\nEXDATE:20261104T080000,"
                      "20261109T080000\r\n"));
    CHECK(
        strstr(out, "BEGIN:VALARM\r\nTRIGGER;RELATED=END:PT0S\r\nACTION:AUDIO\r\nEND:VALARM\r\n"));
    CHECK(strstr(out, "SUMMARY:Breakfast\r\n"));
    CHECK(strstr(out, "TRIGGER:-PT5M\r\n"));
    CHECK(strstr(out, "END:VCALENDAR\r\n"));

    /* Reloaded from the new file, same events in the same order. */
    CHECK_EQ(find("Design review"), rv);
    CHECK_EQ(dbk_db_get(find("Design review"))->start, 10 * 60);
    CHECK_EQ(dbk_db_day(D(2026, 11, 9), idx, NULL, 16), 0);
    CHECK_EQ(find("Breakfast"), 5);

    /* The alarm scan (no database) agrees. */
    char label[40];
    CHECK_EQ(dbk_scan_next_alarm(now, label, sizeof(label)), now + 105 * 60);
    CHECK(!strcmp(label, "Design review\n10:00 am"));
    int64_t b =
        tz_utc(dt_to_secs(&(dt_t){.year = 2026, .month = 11, .day = 24, .hour = 6, .min = 55}));
    CHECK_EQ(dbk_scan_next_alarm(now + 2 * 3600, label, sizeof(label)), b);
    CHECK(!strcmp(label, "Breakfast\n7:00 am"));

    /* An event's alarm sound (X-ALMANAC-SOUND in its VALARM, 2026-12-28): kept, read back,
     * and found by the scan with its alarm. */
    char snd[ALERTSND_SPEC];
    int dr = find("Design review");
    CHECK(!strcmp(dbk_db_text(dr, DBK_T_SOUND), ""));
    CHECK(dbk_db_set_sound(dr, "file:Bell, big"));
    CHECK_EQ(dbk_db_save(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(strstr(out, "TRIGGER:-PT15M\r\nX-ALMANAC-SOUND:file:Bell\\, big\r\nEND:VALARM\r\n"));
    CHECK_EQ(dbk_db_load(), 6);
    dr = find("Design review");
    CHECK(!strcmp(dbk_db_text(dr, DBK_T_SOUND), "file:Bell, big"));
    CHECK(!strcmp(dbk_db_text(find("Breakfast"), DBK_T_SOUND), ""));
    CHECK_EQ(dbk_scan_next_alarm(now, label, sizeof(label)), now + 105 * 60);
    dbk_scan_alarm_sound(snd, sizeof(snd));
    CHECK(!strcmp(snd, "file:Bell, big"));
    CHECK_EQ(dbk_scan_next_alarm(now + 2 * 3600, label, sizeof(label)), b);
    dbk_scan_alarm_sound(snd, sizeof(snd));
    CHECK(!strcmp(snd, "")); /* Breakfast: Date Book's */
    CHECK(dbk_db_set_text(dr, "Design review", "Bring samples")); /* other changes keep it */
    CHECK(!strcmp(dbk_db_text(dr, DBK_T_SOUND), "file:Bell, big"));
    CHECK(dbk_db_set_sound(dr, ""));
    CHECK_EQ(dbk_db_save(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(strstr(out, "X-ALMANAC-SOUND") == NULL);
    CHECK_EQ(dbk_db_load(), 6);

    /* A new file starts with our own header. */
    hal_fs_remove(DBK_FILE);
    CHECK_EQ(dbk_db_load(), 0);
    x.freq = DBK_MONTHLY;
    x.mweek = 2;
    x.wdays = 1 << 2; /* second Tuesday */
    x.flags = DBK_F_NEWRULE;
    x.start = DBK_UNTIMED;
    x.alarm = 1440;
    x.until = D(2027, 6, 30);
    CHECK_EQ(dbk_db_add(&x, "Board, meeting; agenda", "line1\nline2"), 0);
    CHECK_EQ(save_checked(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(!strncmp(out, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Almanac//Date Book//EN\r\n",
                   64));
    CHECK(strstr(out, "DTSTART;VALUE=DATE:20261124\r\nDTEND;VALUE=DATE:20261125\r\n"));
    CHECK(strstr(out, "SUMMARY:Board\\, meeting\\; agenda\r\nDESCRIPTION:line1\\nline2\r\n"));
    CHECK(strstr(out, "RRULE:FREQ=MONTHLY;BYDAY=2TU;UNTIL=20270630\r\n"));
    CHECK(strstr(out, "TRIGGER:-P1D\r\n"));
    CHECK_EQ(dbk_db_count(), 1);
    CHECK(!strcmp(dbk_db_text(0, DBK_T_SUMMARY), "Board, meeting; agenda"));
    CHECK(dbk_starts_on(dbk_db_get(0), D(2026, 12, 8)));

    test_zones();

    /* Damaged: never overwritten. */
    const char *bad = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nDTSTART:20261120\r\n";
    CHECK_EQ(fs_write_file(DBK_FILE, bad, (int)strlen(bad)), 0);
    dbk_db_load();
    CHECK(!dbk_db_writable());
    CHECK(save_checked() < 0);
    const char *junk = "hello\n";
    CHECK_EQ(fs_write_file(DBK_FILE, junk, (int)strlen(junk)), 0);
    dbk_db_load();
    CHECK(!dbk_db_writable());

    test_ids();
    test_beam();
    test_subs();
    TEST_MAIN_END();
}
