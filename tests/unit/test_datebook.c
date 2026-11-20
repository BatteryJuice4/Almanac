/* test_datebook.c — Date Book storage: iCalendar parsing, repeat rules, alarms, and
 * saving that keeps what the device does not understand. */
#include <string.h>

#include "apps/datebook/dbk_db.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

#define D(y, m, d) dt_days_from_civil(y, m, d)

static int find(const char *summary)
{
    for (int i = 0; i < dbk_db_count(); i++) {
        if (!strcmp(dbk_db_text(i, DBK_T_SUMMARY), summary)) {
            return i;
        }
    }
    return -1;
}

static const char *s_file =
    "BEGIN:VCALENDAR\r\n"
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

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    cfg_set_int("clock.utc_offset", 60); /* UTC+1 */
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
    int n = dbk_db_day(D(2026, 11, 2), idx, 16);
    CHECK(n == 1 && idx[0] == su);
    CHECK_EQ(dbk_db_day(D(2026, 11, 4), idx, 16), 0); /* excluded */
    CHECK_EQ(dbk_db_day(D(2026, 11, 3), idx, 16), 0);

    /* Yearly on Feb 29: leap years only. */
    int ld = find("Leap day");
    e = dbk_db_get(ld);
    CHECK_EQ(dbk_next_start(e, D(2025, 1, 1)), D(2028, 2, 29));
    CHECK(!dbk_starts_on(e, D(2027, 2, 28)));

    /* UTC times moved by the offset; last Tuesday of the month. */
    int cn = find("Club night");
    e = dbk_db_get(cn);
    CHECK_EQ(e->start, 19 * 60 + 30);
    CHECK_EQ(e->mweek, -1);
    CHECK(dbk_starts_on(e, D(2026, 11, 24)));
    CHECK(dbk_starts_on(e, D(2026, 12, 29)));
    CHECK(!dbk_starts_on(e, D(2026, 12, 22)));
    CHECK_EQ(dbk_next_start(e, D(2027, 2, 24)), DBK_NO_DAY); /* last Tue Feb 2027 = 23rd */

    /* A rule we do not handle: first date only. */
    int od = find("Odd rule");
    e = dbk_db_get(od);
    CHECK(e->flags & DBK_F_CUSTOM);
    CHECK(dbk_starts_on(e, D(2026, 11, 5)));
    CHECK(!dbk_starts_on(e, D(2026, 12, 3)));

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
    n = dbk_db_day(D(2026, 11, 24), idx, 16);
    CHECK_EQ(n, 3);
    CHECK(idx[0] == ts && idx[1] == nw && idx[2] == cn);

    /* Alarms: the earliest after now, across events. */
    int64_t now = dt_to_secs(&(dt_t){.year = 2026, .month = 11, .day = 20, .hour = 8});
    CHECK_EQ(dbk_next_alarm(dbk_db_get(rv), NULL, now), now + 45 * 60);
    CHECK_EQ(dbk_next_alarm(dbk_db_get(rv), NULL, now + 45 * 60), -1);

    /* Save: untouched events and calendar lines come back byte for byte. */
    dbk_db_exclude(su, D(2026, 11, 9));
    CHECK(dbk_db_set_text(rv, "Design review", "Bring samples"));
    dbk_db_get(rv)->start = 10 * 60;
    dbk_db_get(rv)->end = 11 * 60;
    dbk_db_remove(od);
    CHECK_EQ(dbk_db_save(), 0);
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
    CHECK(strstr(out, "DTSTART:20261120T100000\r\nDTEND:20261120T110000\r\n"
                      "SUMMARY:Design review\r\nDESCRIPTION:Bring samples\r\n"
                      "LOCATION:Room 4\r\nBEGIN:VALARM\r\n"));
    CHECK(strstr(out, "TRIGGER:-PT15M\r\n"));
    CHECK(strstr(out, "RRULE:FREQ=WEEKLY;BYDAY=MO,WE;COUNT=6\r\nEXDATE:20261104T080000,"
                      "20261109T080000\r\n"));
    CHECK(strstr(out, "BEGIN:VALARM\r\nTRIGGER;RELATED=END:PT0S\r\nACTION:AUDIO\r\nEND:VALARM\r\n"));
    CHECK(strstr(out, "SUMMARY:Breakfast\r\n"));
    CHECK(strstr(out, "TRIGGER:-PT5M\r\n"));
    CHECK(strstr(out, "END:VCALENDAR\r\n"));

    /* Reloaded from the new file, same events in the same order. */
    CHECK_EQ(find("Design review"), rv);
    CHECK_EQ(dbk_db_get(find("Design review"))->start, 10 * 60);
    CHECK_EQ(dbk_db_day(D(2026, 11, 9), idx, 16), 0);
    CHECK_EQ(find("Breakfast"), 5);

    /* The alarm scan (no database) agrees. */
    char label[40];
    CHECK_EQ(dbk_scan_next_alarm(now, label, sizeof(label)), now + 105 * 60);
    CHECK(!strcmp(label, "Design review\n10:00 am"));
    int64_t b = dt_to_secs(&(dt_t){.year = 2026, .month = 11, .day = 24, .hour = 6, .min = 55});
    CHECK_EQ(dbk_scan_next_alarm(now + 2 * 3600, label, sizeof(label)), b);
    CHECK(!strcmp(label, "Breakfast\n7:00 am"));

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
    CHECK_EQ(dbk_db_save(), 0);
    CHECK(fs_read_file(DBK_FILE, out, sizeof(out)) > 0);
    CHECK(!strncmp(out, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Pico PDA//Date Book//EN\r\n",
                   65));
    CHECK(strstr(out, "DTSTART;VALUE=DATE:20261124\r\nDTEND;VALUE=DATE:20261125\r\n"));
    CHECK(strstr(out, "SUMMARY:Board\\, meeting\\; agenda\r\nDESCRIPTION:line1\\nline2\r\n"));
    CHECK(strstr(out, "RRULE:FREQ=MONTHLY;BYDAY=2TU;UNTIL=20270630\r\n"));
    CHECK(strstr(out, "TRIGGER:-P1D\r\n"));
    CHECK_EQ(dbk_db_count(), 1);
    CHECK(!strcmp(dbk_db_text(0, DBK_T_SUMMARY), "Board, meeting; agenda"));
    CHECK(dbk_starts_on(dbk_db_get(0), D(2026, 12, 8)));

    /* Damaged: never overwritten. */
    const char *bad = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nDTSTART:20261120\r\n";
    CHECK_EQ(fs_write_file(DBK_FILE, bad, (int)strlen(bad)), 0);
    dbk_db_load();
    CHECK(!dbk_db_writable());
    CHECK(dbk_db_save() < 0);
    const char *junk = "hello\n";
    CHECK_EQ(fs_write_file(DBK_FILE, junk, (int)strlen(junk)), 0);
    dbk_db_load();
    CHECK(!dbk_db_writable());

    TEST_MAIN_END();
}
