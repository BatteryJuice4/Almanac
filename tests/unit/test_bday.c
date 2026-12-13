/* test_bday.c — birthdays (apps/address/bday.h): the forms they are written and typed in, the
 * vCard's BDAY read, kept and written, and the list Date Book shows. */
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/address/bday.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "pda.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

static char s_file[16384];

static void reads(const char *s, int y, int m, int d)
{
    int a, b, c;
    CHECK(bday_parse(s, &a, &b, &c));
    CHECK(a == y && b == m && c == d);
}

static void typed(const char *s, const char *want)
{
    int y, m, d;
    char got[16] = "";
    if (bday_typed(s, 2026, &y, &m, &d)) {
        bday_format(y, m, d, got, sizeof(got));
    }
    CHECK(!strcmp(got, want));
}

static bool has(const char *text)
{
    return strstr(s_file, text) != NULL;
}

static int card(const char *last)
{
    for (int i = 0; i < addr_db_count(); i++) {
        if (!strcmp(addr_db_field(i, ADDR_LAST), last)) {
            return i;
        }
    }
    return -1;
}

static void set(const char *last, int field, const char *value)
{
    static char buf[ADDR_EDIT_FIELDS][128];
    const char *v[ADDR_EDIT_FIELDS];
    int rec = card(last);
    CHECK(rec >= 0);
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        snprintf(buf[i], sizeof(buf[i]), "%s", i == field ? value : addr_db_field(rec, i));
        v[i] = buf[i];
    }
    CHECK(addr_db_set(rec, v));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    g_fake_rtc = (int64_t)dt_days_from_civil(2026, 12, 13) * 86400;

    reads("1990-05-21", 1990, 5, 21);
    reads("19900521", 1990, 5, 21);
    reads("--0521", 0, 5, 21);
    reads("--02-29", 0, 2, 29);
    reads("1990-05-21T00:00:00Z", 1990, 5, 21);
    int y, m, d;
    CHECK(!bday_parse("", &y, &m, &d));
    CHECK(!bday_parse("1990", &y, &m, &d));
    CHECK(!bday_parse("1991-02-29", &y, &m, &d));
    CHECK(!bday_parse("1990-13-01", &y, &m, &d));
    CHECK(!bday_parse("spring 1960", &y, &m, &d));

    typed("5/21/1990", "1990-05-21");
    typed(" 5/21/90 ", "1990-05-21");
    typed("1/2/24", "2024-01-02");
    typed("12/31", "--12-31");
    typed("1990-05-21", "1990-05-21");
    typed("5/21/", "");
    typed("5/", "");
    typed("21/5/1990", "");
    typed("5/21/199", "");
    typed("5/21/1990 or so", "");
    typed("soon", "");

    const char *vcf =
        "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Okafor;Ada;;;\r\nFN:Ada Okafor\r\nUID:a\r\n"
        "BDAY;VALUE=date:1990-05-21\r\nEND:VCARD\r\n"
        "BEGIN:VCARD\r\nVERSION:4.0\r\nN:Holm;Lars;;;\r\nFN:Lars Holm\r\nUID:b\r\n"
        "BDAY:19881213\r\nEND:VCARD\r\n"
        "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Apple;Amy;;;\r\nFN:Amy Apple\r\nUID:c\r\n"
        "BDAY;X-APPLE-OMIT-YEAR=1604:1604-02-29\r\nEND:VCARD\r\n"
        "BEGIN:VCARD\r\nVERSION:4.0\r\nN:Old;Olga;;;\r\nFN:Olga Old\r\nUID:d\r\n"
        "BDAY;VALUE=text:circa 1800\r\nEND:VCARD\r\n"
        "BEGIN:VCARD\r\nVERSION:3.0\r\nN:;;;;\r\nFN:Acme\r\nORG:Acme\r\nUID:e\r\nCLASS:PRIVATE\r\n"
        "BDAY:--1213\r\nEND:VCARD\r\n"
        "BEGIN:VCARD\r\nVERSION:3.0\r\nN:None;Ned;;;\r\nFN:Ned None\r\nUID:f\r\nEND:VCARD\r\n";
    fs_mkdirs(FS_DATA_DIR);
    CHECK_EQ(fs_write_file(ADDR_FILE, vcf, (int)strlen(vcf)), 0);
    size_t mark = os_app_heap_mark();
    for (int pass = 0; pass < 2; pass++) { /* read, then from the index */
        os_app_heap_release(mark);
        CHECK(addr_db_init());
        CHECK_EQ(addr_db_load(), 6);
        CHECK(!strcmp(addr_db_bday(card("Okafor")), "1990-05-21"));
        CHECK(!strcmp(addr_db_bday(card("Holm")), "1988-12-13"));
        CHECK(!strcmp(addr_db_bday(card("Apple")), "--02-29"));
        CHECK(!strcmp(addr_db_bday(card("Old")), "circa 1800"));
        CHECK(!strcmp(addr_db_bday(card("None")), ""));
        CHECK(!strcmp(addr_db_field(card("Okafor"), ADDR_BDAY), "1990-05-21"));
    }

    /* Cards changed otherwise keep it, in the form their version has. */
    set("Okafor", ADDR_CITY, "Lagos");
    set("Holm", ADDR_CITY, "Bergen");
    set("Apple", ADDR_CITY, "Cork");
    set("Old", ADDR_CITY, "Riga");
    set("None", ADDR_BDAY, "--07-04");
    CHECK(!strcmp(addr_db_bday(card("None")), "--07-04")); /* before it is saved, too */
    CHECK_EQ(addr_db_save(), 0);
    addr_db_close();
    int n = fs_read_file(ADDR_FILE, s_file, sizeof(s_file) - 1);
    CHECK(n > 0);
    CHECK(has("\r\nBDAY:1990-05-21\r\n"));
    CHECK(has("\r\nBDAY:19881213\r\n"));
    CHECK(has("\r\nBDAY:--0229\r\n") && !has("1604"));
    CHECK(has("\r\nBDAY;VALUE=text:circa 1800\r\n"));
    CHECK(has("\r\nBDAY:--0704\r\n"));

    /* The list, in order of the year. */
    os_app_heap_release(mark);
    const bday_t *b;
    CHECK_EQ(bday_load(&b), 5);
    CHECK(!strcmp(b[0].name, "Amy Apple") && !strcmp(b[1].name, "Ada Okafor"));
    CHECK(!strcmp(b[3].name, "Acme") && b[3].priv && !b[4].priv);
    CHECK_EQ(os_app_heap_mark() - mark >= 5 * sizeof(bday_t), 1);
    CHECK(os_app_heap_mark() - mark < 6 * sizeof(bday_t));

    int32_t day = dt_days_from_civil(2026, 12, 13);
    char t[80];
    int i = bday_on(b, 5, day, 0);
    CHECK_EQ(i, 3);
    bday_title(&b[i], day, t, sizeof(t));
    CHECK(!strcmp(t, "Acme's birthday"));
    i = bday_on(b, 5, day, i + 1);
    CHECK_EQ(i, 4);
    bday_title(&b[i], day, t, sizeof(t));
    CHECK(!strcmp(t, "Lars Holm turns 38"));
    CHECK_EQ(bday_on(b, 5, day, i + 1), -1);
    CHECK_EQ(bday_on(b, 5, dt_days_from_civil(1980, 12, 13), 4), -1); /* not born yet */
    /* February 29 */
    CHECK_EQ(bday_on(b, 5, dt_days_from_civil(2027, 2, 28), 0), 0);
    CHECK_EQ(bday_on(b, 5, dt_days_from_civil(2028, 2, 28), 0), -1);
    CHECK_EQ(bday_on(b, 5, dt_days_from_civil(2028, 2, 29), 0), 0);

    /* Card apps' agenda has them, before the day's events; the caller's memory stays. */
    os_app_heap_release(mark);
    pda_agenda_item_t it[4];
    size_t before = os_app_heap_mark();
    CHECK_EQ(pda_agenda((int64_t)day * 86400, 1, it, 4), 2); /* (no password: private shows) */
    CHECK(!strcmp(it[0].title, "Acme's birthday") && !strcmp(it[1].title, "Lars Holm turns 38"));
    CHECK_EQ(it[1].start, (int64_t)day * 86400);
    CHECK_EQ(it[1].minutes, -1);
    CHECK_EQ(os_app_heap_mark(), before);

    TEST_MAIN_END();
}
