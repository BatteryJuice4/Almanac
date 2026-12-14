/* test_dbk_index.c — the Date Book index (os/dbindex.h): a large calendar read once and
 * then from the index, days and texts the same either way, saving, a calendar changed
 * behind the index's back, a damaged index, and a received event. */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "apps/datebook/dbk_db.h"
#include "hal.h"
#include "os/dbindex.h"
#include "os/dt.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

#define IDX DBX_DIR "/datebook.idx"
#define BIG 18000
#define D(y, m, d) dt_days_from_civil(y, m, d)

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); /* not the clock: a busy PC must not fail it */
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* BIG events over 2026-2027: every 50th repeats weekly (and has a moved date), every
 * 7th is all-day, every 3rd is in New York time; all have notes and a kept line. */
static void write_big(void)
{
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, DBK_FILE), 0);
    fs_writer_puts(&w, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//EN\r\n"
                       "BEGIN:VTIMEZONE\r\nTZID:America/New_York\r\nEND:VTIMEZONE\r\n");
    for (int k = 0; k < BIG; k++) {
        int y, m, d;
        dt_civil_from_days(D(2026, 1, 1) + k % 730, &y, &m, &d);
        fs_writer_printf(&w, "BEGIN:VEVENT\r\nUID:ev-%05d\r\nSUMMARY:Event %d\r\n", k, k);
        if (k % 7 == 0) {
            fs_writer_printf(&w, "DTSTART;VALUE=DATE:%04d%02d%02d\r\n", y, m, d);
        } else {
            fs_writer_printf(&w, "DTSTART%s:%04d%02d%02dT%02d0000\r\n",
                             k % 3 == 0 ? ";TZID=America/New_York" : "", y, m, d, 8 + k % 10);
            fs_writer_printf(&w, "DURATION:PT1H\r\n");
        }
        if (k % 50 == 1) {
            fs_writer_puts(&w, "RRULE:FREQ=WEEKLY;COUNT=10\r\n");
        }
        fs_writer_printf(&w, "DESCRIPTION:note %d\r\nLOCATION:Room %d\r\nEND:VEVENT\r\n", k, k % 9);
        if (k % 50 == 1) { /* its second date, moved a day later */
            int y2, m2, d2;
            dt_civil_from_days(D(2026, 1, 1) + k % 730 + 7, &y2, &m2, &d2);
            int y3, m3, d3;
            dt_civil_from_days(D(2026, 1, 1) + k % 730 + 8, &y3, &m3, &d3);
            const char *tz = k % 3 == 0 ? ";TZID=America/New_York" : "";
            fs_writer_printf(&w, "BEGIN:VEVENT\r\nUID:ev-%05d\r\nSUMMARY:Event %d moved\r\n", k, k);
            fs_writer_printf(&w, "RECURRENCE-ID%s:%04d%02d%02dT%02d0000\r\n", tz, y2, m2, d2,
                             8 + k % 10);
            fs_writer_printf(&w, "DTSTART%s:%04d%02d%02dT%02d0000\r\nDURATION:PT1H\r\nEND:VEVENT\r\n",
                             tz, y3, m3, d3, 8 + k % 10);
        }
    }
    fs_writer_puts(&w, "END:VCALENDAR\r\n");
    CHECK_EQ(fs_writer_commit(&w), 0);
}

/* A digest of every day of 2026-2027: which events, at what local start. */
static uint32_t days_digest(void)
{
    uint32_t h = 2166136261u;
    int16_t idx[128], start[128];
    for (int32_t day = D(2026, 1, 1); day < D(2028, 1, 1); day++) {
        int n = dbk_db_day(day, idx, start, 128);
        for (int i = 0; i < n; i++) {
            h = (h ^ (uint32_t)idx[i]) * 16777619u;
            h = (h ^ (uint16_t)start[i]) * 16777619u;
        }
        h = (h ^ (uint32_t)n) * 16777619u;
    }
    return h;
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

static bool has_index(void)
{
    hal_fs_entry_t e;
    return hal_fs_stat(IDX, &e) == 0 && e.size > 0;
}

#define AL(t) "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:" t "\r\nEND:VALARM\r\n"

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs(FS_DATA_DIR);
    CHECK(dbk_db_init());

    /* ---- A large calendar ---- */
    write_big();
    int total = BIG + BIG / 50;
    double t0 = now_s();
    CHECK_EQ(dbk_db_load(), total);
    double t1 = now_s();
    CHECK(dbk_db_writable());
    dbx_flush(); /* (written when the device is idle) */
    CHECK(has_index());
    uint32_t read_days = days_digest();
    dbx_forget(); /* the index file, not its copy in memory */
    double t2 = now_s();
    CHECK_EQ(dbk_db_load(), total);
    double t3 = now_s();
    CHECK_EQ(days_digest(), read_days); /* the index gives the same days */
    double t3b = now_s();
    CHECK_EQ(dbk_db_load(), total); /* and its copy in memory */
    double t3c = now_s();
    CHECK_EQ(days_digest(), read_days);
    printf("%d events: read %.0f ms, from the index %.0f ms, from memory %.0f ms; two years of "
           "days %.0f ms\n",
           total, (t1 - t0) * 1e3, (t3 - t2) * 1e3, (t3c - t3b) * 1e3, (t2 - t1) * 1e3);
    CHECK(t3 - t2 < (t1 - t0) / 2);

    /* Texts read from the file when asked for; the summary is in memory. */
    int k = find("Event 12345");
    CHECK(k >= 0);
    CHECK(!strcmp(dbk_db_text(k, DBK_T_NOTE), "note 12345"));
    CHECK(!strcmp(dbk_db_text(k, DBK_T_UID), "ev-12345"));
    CHECK_EQ(dbk_db_find_uid("ev-12345"), k);
    CHECK_EQ(dbk_db_find_uid("nobody"), -1);
    /* A series with a moved date: its second date is hidden, the moved one shows. */
    int ser = find("Event 51"), mv = find("Event 51 moved");
    CHECK(ser >= 0 && mv >= 0);
    CHECK_EQ(dbk_db_find_uid("ev-00051"), ser);
    int32_t first = dbk_db_get(ser)->day;
    CHECK(dbk_on_day(dbk_db_get(ser), NULL, first + 7)); /* the rule alone */
    int16_t idx[128];
    int n = dbk_db_day(first + 7, idx, NULL, 128);
    for (int i = 0; i < n; i++) {
        CHECK(idx[i] != ser);
    }
    n = dbk_db_day(first + 8, idx, NULL, 128);
    bool seen = false;
    for (int i = 0; i < n; i++) {
        seen |= idx[i] == mv;
    }
    CHECK(seen);

    /* Change one, exclude a date of another, remove a series (and its moved date), add
     * one, save: the days are as a fresh read of the new file gives them. */
    CHECK(dbk_db_set_text(k, "Renamed", "new note"));
    int ser2 = find("Event 101");
    CHECK(dbk_db_exclude(ser2, dbk_db_get(ser2)->day + 14));
    dbk_db_remove(find("Event 151"));
    CHECK_EQ(find("Event 151 moved"), -1);
    dbk_event_t x;
    memset(&x, 0, sizeof(x));
    x.day = D(2027, 6, 1);
    x.start = 9 * 60;
    x.end = 10 * 60;
    x.alarm = DBK_NO_ALARM;
    x.span = 1;
    x.interval = 1;
    x.until = DBK_FOREVER;
    CHECK(dbk_db_add(&x, "Added", "") >= 0);
    double t4 = now_s();
    CHECK_EQ(dbk_db_save(), 0);
    printf("save %.0f ms\n", (now_s() - t4) * 1e3);
    total -= 2;
    total += 1;
    CHECK_EQ(dbk_db_count(), total);
    uint32_t saved_days = days_digest();
    k = find("Renamed");
    CHECK(k >= 0 && !strcmp(dbk_db_text(k, DBK_T_NOTE), "new note"));
    CHECK(!strcmp(dbk_db_text(k, DBK_T_UID), "ev-12345"));
    hal_fs_remove(IDX);
    CHECK_EQ(dbk_db_load(), total);
    CHECK_EQ(days_digest(), saved_days);
    CHECK(!strcmp(dbk_db_text(find("Renamed"), DBK_T_NOTE), "new note"));
    dbx_flush(); /* (written when the device is idle) */
    CHECK(has_index());
    CHECK_EQ(dbk_db_load(), total); /* and from the new index (in memory) */
    CHECK_EQ(days_digest(), saved_days);
    dbx_forget();
    CHECK_EQ(dbk_db_load(), total); /* (on the card) */
    CHECK_EQ(days_digest(), saved_days);

    /* ---- A small calendar changed behind the index's back ---- */
    const char *a = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:x\r\nDTSTART;VALUE=DATE:20261201\r\n"
                    "SUMMARY:Alpha\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    CHECK_EQ(fs_write_file(DBK_FILE, a, (int)strlen(a)), 0);
    CHECK_EQ(dbk_db_load(), 1);
    const char *b = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:x\r\nDTSTART;VALUE=DATE:20261202\r\n"
                    "SUMMARY:Bravo\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n"; /* same size */
    CHECK_EQ(fs_write_file(DBK_FILE, b, (int)strlen(b)), 0);
    CHECK_EQ(dbk_db_load(), 1);
    CHECK(!strcmp(dbk_db_text(0, DBK_T_SUMMARY), "Bravo"));
    CHECK_EQ(dbk_db_get(0)->day, D(2026, 12, 2));
    /* A received event goes in before END:VCALENDAR: read again, nothing missed. */
    const char *beam = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:y\r\n"
                       "DTSTART;VALUE=DATE:20261203\r\nSUMMARY:Charlie\r\nEND:VEVENT\r\n"
                       "END:VCALENDAR\r\n";
    char uid[64];
    CHECK_EQ(dbk_db_import(beam, (int)strlen(beam), uid, sizeof(uid)), 0);
    CHECK_EQ(dbk_db_load(), 2);
    CHECK_EQ(find("Charlie"), 1);
    /* A damaged index: rebuilt. */
    static char buf[4096];
    dbx_flush();
    int len = fs_read_file(IDX, buf, sizeof(buf));
    CHECK(len > 40);
    buf[len - 8] ^= 0x5a;
    CHECK_EQ(fs_write_file(IDX, buf, len), 0);
    dbx_forget();
    CHECK_EQ(dbk_db_load(), 2);
    CHECK(!strcmp(dbk_db_text(1, DBK_T_SUMMARY), "Charlie"));
    /* The next alarm, from the index and from the file: the same. Zones, a series with a
     * moved and a left-out date, custom rules, two at once. And the same events with the
     * zone after them, which need a pass more. */
    static const char *const zone =
        "BEGIN:VTIMEZONE\r\nTZID:My/Zone\r\nBEGIN:STANDARD\r\nDTSTART:19700101T000000\r\n"
        "TZOFFSETFROM:+0530\r\nTZOFFSETTO:+0530\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n";
    static const char *const events =
        "BEGIN:VEVENT\r\nUID:s\r\nDTSTART;TZID=My/Zone:20261201T093000\r\nRRULE:FREQ=DAILY\r\n"
        "EXDATE;TZID=My/Zone:20261204T093000\r\nSUMMARY:Series\r\n" AL("-PT10M") "END:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:s\r\nRECURRENCE-ID;TZID=My/Zone:20261206T093000\r\n"
        "DTSTART;TZID=My/Zone:20261206T150000\r\nSUMMARY:Moved\r\n" AL("-PT5M") "END:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:c\r\nDTSTART:20261130T200000\r\n"
        "RRULE:FREQ=MONTHLY;BYDAY=MO,TU;BYSETPOS=-1\r\nSUMMARY:Custom rule\r\n" AL("-P1D") "END:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:u\r\nDTSTART:20261208T040000Z\r\nSUMMARY:Same time\r\n" AL("-PT10M")
        "END:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:d\r\nDTSTART;VALUE=DATE:20261210\r\nSUMMARY:All day\r\n" AL("-PT60M")
        "END:VEVENT\r\n";
    uint32_t digest = 0;
    for (int after = 0; after < 2; after++) {
        static char cal[4096];
        int cn = snprintf(cal, sizeof(cal), "BEGIN:VCALENDAR\r\n%s%sEND:VCALENDAR\r\n",
                          after ? events : zone, after ? zone : events);
        CHECK_EQ(fs_write_file(DBK_FILE, cal, cn), 0);
        dbx_drop("datebook");
        static int64_t want[200];
        static char says[200][64], label[64];
        int64_t from = (int64_t)D(2026, 11, 28) * 86400;
        for (int i = 0; i < 200; i++) {
            want[i] = dbk_scan_next_alarm(from + i * 7000, says[i], sizeof(says[i]));
        }
        CHECK(want[0] > from);
        CHECK_EQ(dbk_db_load(), 5); /* (makes the index) */
        for (int round = 0; round < 2; round++) {
            for (int i = 0; i < 200; i++) {
                CHECK_EQ(dbk_scan_next_alarm(from + i * 7000, label, sizeof(label)), want[i]);
                CHECK(!strcmp(label, says[i]));
            }
            dbx_forget(); /* then read from the card */
        }
        digest = after ? digest : days_digest();
        CHECK_EQ(days_digest(), digest);
        /* Saved with nothing changed: byte for byte the same. */
        CHECK_EQ(dbk_db_save(), 0);
        static char got[4096];
        int gn = fs_read_file(DBK_FILE, got, sizeof(got));
        CHECK(strstr(got, zone) != NULL);
        CHECK(strstr(got, events) != NULL);
        CHECK(gn > cn);
        CHECK_EQ(days_digest(), digest);
    }
    /* No file: nothing. */
    hal_fs_remove(DBK_FILE);
    CHECK_EQ(dbk_db_load(), 0);

    TEST_MAIN_END();
}
