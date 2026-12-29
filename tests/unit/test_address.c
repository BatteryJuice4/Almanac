/* test_address.c — Address Book storage: vCard 2.1/3.0/4.0 parsing, name order, look up,
 * and saving that keeps what the device does not understand. */
#include <string.h>

#include "apps/address/addr_db.h"
#include "os/fs.h"
#include "os/recid.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

/* Removes every line that starts with `prefix` (the new UID lines), in place. */
static void drop_lines(char *s, const char *prefix)
{
    size_t k = strlen(prefix);
    char *r = s, *w = s;
    while (*r) {
        char *nl = strchr(r, '\n');
        size_t n = nl ? (size_t)(nl - r + 1) : strlen(r);
        if (strncmp(r, prefix, k) != 0) {
            memmove(w, r, n);
            w += n;
        }
        r += n;
    }
    *w = '\0';
}

static int count(const char *s, const char *what)
{
    int n = 0;
    for (const char *p = strstr(s, what); p; p = strstr(p + 1, what)) {
        n++;
    }
    return n;
}

static int find(const char *last)
{
    for (int i = 0; i < addr_db_count(); i++) {
        if (!strcmp(addr_db_field(i, ADDR_LAST), last)) {
            return i;
        }
    }
    return -1;
}

static const char *s_file =
    "BEGIN:VCARD\r\n"
    "VERSION:3.0\r\n"
    "N:Okafor;Ada;M.;Dr.;\r\n"
    "FN:Dr. Ada M. Okafor\r\n"
    "ORG:Example Labs;Hardware\r\n"
    "TITLE:Engineer\r\n"
    "TEL;TYPE=WORK,VOICE:+1 555 0100\r\n"
    "TEL;TYPE=CELL:+1 555 0101\r\n"
    "TEL;TYPE=WORK,FAX:+1 555 0102\r\n"
    "TEL;TYPE=HOME:+1 555 0103\r\n"
    "TEL;TYPE=WORK:+1 555 0104\r\n"
    "EMAIL;TYPE=INTERNET:ada@example.com\r\n"
    "ADR;TYPE=WORK:;Suite 4;1 Main St;Springfield;IL;62701;USA\r\n"
    "PHOTO;ENCODING=b;TYPE=JPEG:/9j/4AAQSkZJRgABAQEASABIAAD/2wBDAAMCAgMCAgMDAwMEAwMEBQgFBQQEBQ\r\n"
    " oHBwYIDAoMDAsKCwsNDhIQDQ4RDgsLEBYQERMUFRUVDA8XGBYUGBIUFRT/2wBDAQMEBAUEBQkFBQkU\r\n"
    "NOTE:Met at the\\nexpo\r\n"
    "X-CUSTOM:keep me\r\n"
    "END:VCARD\r\n"
    "BEGIN:VCARD\r\n"
    "VERSION:2.1\r\n"
    "N:Berg;Lars\r\n"
    "TEL;HOME;VOICE:555-2000\r\n"
    "NOTE;ENCODING=QUOTED-PRINTABLE:caf=C3=A9 =\r\n"
    "notes\r\n"
    "END:VCARD\r\n"
    "BEGIN:VCARD\r\n"
    "VERSION:4.0\r\n"
    "FN:Acme Parts\r\n"
    "ORG:Acme Parts\r\n"
    "TEL;VALUE=uri;TYPE=work:tel:+1-555-3000\r\n"
    "END:VCARD\r\n"
    "BEGIN:VCARD\r\n"
    "VERSION:3.0\r\n"
    "N:abbott;Zoe;;;\r\n"
    "FN:Zoe abbott\r\n"
    "X-ALMANAC-RINGTONE:file:My\\, song\r\n" /* docs/alert-sounds.md */
    "X-ALMANAC-TEXTTONE:chirp\r\n"
    "END:VCARD\r\n";

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs(FS_DATA_DIR);
    CHECK(addr_db_init());
    CHECK_EQ(addr_db_load(), 0);
    CHECK(addr_db_writable());

    CHECK_EQ(fs_write_file(ADDR_FILE, s_file, (int)strlen(s_file)), 0);
    CHECK_EQ(addr_db_load(), 4);
    CHECK(addr_db_writable());

    int ada = find("Okafor");
    CHECK_EQ(ada, 0);
    CHECK(!strcmp(addr_db_field(ada, ADDR_FIRST), "Ada"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_COMPANY), "Example Labs"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_TITLE), "Engineer"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_WORK), "+1 555 0100"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_MOBILE), "+1 555 0101"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_OTHER), "+1 555 0102")); /* fax */
    CHECK(!strcmp(addr_db_field(ada, ADDR_HOME), "+1 555 0103"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_EMAIL), "ada@example.com"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_STREET), "1 Main St"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_CITY), "Springfield"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_ZIP), "62701"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_NOTE), "Met at the\nexpo"));
    CHECK(!(addr_db_get(ada)->flags & ADDR_F_LOCKED));

    /* 2.1 quoted-printable note: not shown, card is view-only. */
    int lars = find("Berg");
    CHECK(!strcmp(addr_db_field(lars, ADDR_HOME), "555-2000"));
    CHECK(!strcmp(addr_db_field(lars, ADDR_NOTE), ""));
    CHECK(addr_db_get(lars)->flags & ADDR_F_LOCKED);

    /* 4.0 tel: URI, company-only card. */
    int acme = 2;
    CHECK(!strcmp(addr_db_field(acme, ADDR_WORK), "+1-555-3000"));
    char name[64];
    addr_db_name(acme, name, sizeof(name));
    CHECK(!strcmp(name, "Acme Parts"));

    /* A contact's ringtone and text tone (2026-12-28). */
    CHECK(!strcmp(addr_db_field(3, ADDR_RINGTONE), "file:My, song"));
    CHECK(!strcmp(addr_db_field(3, ADDR_TEXTTONE), "chirp"));
    CHECK(!strcmp(addr_db_field(ada, ADDR_RINGTONE), ""));

    /* Name order: abbott, Acme (company), Berg, Okafor (case-insensitive). */
    CHECK_EQ(addr_db_sorted(0), 3);
    CHECK_EQ(addr_db_sorted(1), acme);
    CHECK_EQ(addr_db_sorted(2), lars);
    CHECK_EQ(addr_db_sorted(3), ada);
    CHECK_EQ(addr_db_lookup("ok"), 3);
    CHECK_EQ(addr_db_lookup("B"), 2);
    CHECK_EQ(addr_db_lookup("c"), 3); /* nearest after */
    addr_db_name(ada, name, sizeof(name));
    CHECK(!strcmp(name, "Okafor, Ada"));

    /* Edit Ada's work phone and the 4.0 card's phone; add a card. */
    const char *v[ADDR_EDIT_FIELDS];
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        v[i] = addr_db_field(ada, i);
    }
    char buf[ADDR_EDIT_FIELDS][64];
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        strcpy(buf[i], v[i]);
        v[i] = buf[i];
    }
    strcpy(buf[ADDR_WORK], "+1 555 0199");
    CHECK(addr_db_set(ada, v));
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        strcpy(buf[i], addr_db_field(acme, i));
    }
    strcpy(buf[ADDR_WORK], "+1-555-3001");
    CHECK(addr_db_set(acme, v));
    const char *nv[ADDR_EDIT_FIELDS] = {0};
    nv[ADDR_LAST] = "Nguyen";
    nv[ADDR_FIRST] = "Minh";
    nv[ADDR_MOBILE] = "555-4000";
    nv[ADDR_NOTE] = "a;b,c";
    nv[ADDR_RINGTONE] = "rise";
    CHECK_EQ(addr_db_add(nv), 4);
    CHECK_EQ(addr_db_sorted(3), 4); /* between Berg and Okafor */
    CHECK_EQ(addr_db_save(), 0);
    CHECK_EQ(addr_db_count(), 5);

    static char out[4096];
    CHECK(fs_read_file(ADDR_FILE, out, sizeof(out)) > 0);
    /* Every card now has exactly one ID; the cards that had none got one line, added
     * after BEGIN. The clock is not set, so no change times (REV). */
    CHECK_EQ(count(out, "\r\nUID:"), 5);
    CHECK_EQ(count(out, "\r\nX-ALMANAC-RINGTONE:rise\r\n"), 1);   /* the new card's */
    CHECK_EQ(count(out, "\r\nX-ALMANAC-RINGTONE:file:My\\, song\r\n"), 1); /* kept */
    CHECK_EQ(count(out, "X-ALMANAC-TEXTTONE:"), 1);
    CHECK(strstr(out, "REV:") == NULL);
    CHECK(strstr(out, "BEGIN:VCARD\r\nUID:"));
    drop_lines(out, "UID:");
    /* Changed card: VERSION, fields with their original parameters (FN unchanged since
     * the name did not change), then the kept lines (extra TEL, PHOTO, X-). */
    CHECK(strstr(out, "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Okafor;Ada;M.;Dr.;\r\n"
                      "FN:Dr. Ada M. Okafor\r\nORG:Example Labs;Hardware\r\nTITLE:Engineer\r\n"
                      "TEL;TYPE=WORK,VOICE:+1 555 0199\r\nTEL;TYPE=HOME:+1 555 0103\r\n"
                      "TEL;TYPE=CELL:+1 555 0101\r\nEMAIL;TYPE=INTERNET:ada@example.com\r\n"
                      "TEL;TYPE=WORK,FAX:+1 555 0102\r\n"
                      "ADR;TYPE=WORK:;Suite 4;1 Main St;Springfield;IL;62701;USA\r\n"
                      "NOTE:Met at the\\nexpo\r\nTEL;TYPE=WORK:+1 555 0104\r\nPHOTO;") == out);
    CHECK(strstr(
        out, " oHBwYIDAoMDAsKCwsNDhIQDQ4RDgsLEBYQERMUFRUVDA8XGBYUGBIUFRT/2wBDAQMEBAUEBQkFBQkU\r\n"
             "X-CUSTOM:keep me\r\nEND:VCARD\r\n"));
    /* Untouched cards: byte for byte. */
    CHECK(strstr(out, "BEGIN:VCARD\r\nVERSION:2.1\r\nN:Berg;Lars\r\nTEL;HOME;VOICE:555-2000\r\n"
                      "NOTE;ENCODING=QUOTED-PRINTABLE:caf=C3=A9 =\r\nnotes\r\nEND:VCARD\r\n"));
    CHECK(strstr(out, "BEGIN:VCARD\r\nVERSION:3.0\r\nN:abbott;Zoe;;;\r\nFN:Zoe abbott\r\n"
                      "X-ALMANAC-RINGTONE:file:My\\, song\r\nX-ALMANAC-TEXTTONE:chirp\r\n"
                      "END:VCARD\r\n"));
    /* vCard 4 URI put back. */
    CHECK(strstr(out, "TEL;VALUE=uri;TYPE=work:tel:+1-555-3001\r\n"));
    /* New card: 3.0, escaped. */
    CHECK(strstr(out, "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Nguyen;Minh;;;\r\nFN:Minh Nguyen\r\n"
                      "TEL;TYPE=CELL:555-4000\r\nNOTE:a\\;b\\,c\r\nX-ALMANAC-RINGTONE:rise\r\n"
                      "END:VCARD\r\n"));

    /* Reloaded: same order of records, same values, and the IDs are kept. */
    CHECK_EQ(find("Okafor"), ada);
    char ada_uid[RECID_MAX], zoe_uid[RECID_MAX];
    strcpy(ada_uid, addr_db_field(ada, ADDR_UID));
    strcpy(zoe_uid, addr_db_field(find("abbott"), ADDR_UID));
    CHECK_EQ(strlen(ada_uid), RECID_LEN);
    CHECK(strcmp(ada_uid, zoe_uid) != 0);
    CHECK_EQ(addr_db_save(), 0); /* nothing changed: the same IDs again */
    CHECK(!strcmp(addr_db_field(ada, ADDR_UID), ada_uid));
    CHECK(!strcmp(addr_db_field(find("abbott"), ADDR_UID), zoe_uid));
    CHECK(!strcmp(addr_db_field(ada, ADDR_WORK), "+1 555 0199"));
    CHECK(!strcmp(addr_db_field(4, ADDR_NOTE), "a;b,c"));

    /* Renaming rewrites FN. */
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        strcpy(buf[i], addr_db_field(4, i));
    }
    strcpy(buf[ADDR_FIRST], "Linh");
    g_fake_rtc = 1795534200; /* 2026-11-24 15:30:00 UTC: change times now */
    char minh_uid[RECID_MAX];
    strcpy(minh_uid, addr_db_field(4, ADDR_UID));
    CHECK(addr_db_set(4, v));
    addr_db_remove(lars);
    CHECK_EQ(addr_db_save(), 0);
    CHECK(fs_read_file(ADDR_FILE, out, sizeof(out)) > 0);
    CHECK(strstr(out, "FN:Linh Nguyen\r\n"));
    /* The edited card keeps its ID and gets REV; the others are untouched. */
    CHECK(!strcmp(addr_db_field(find("Nguyen"), ADDR_UID), minh_uid));
    CHECK(!strcmp(addr_db_field(find("Nguyen"), ADDR_REV), "20261124T153000Z"));
    CHECK_EQ(count(out, "REV:20261124T153000Z\r\n"), 1);
    /* Marking a card private is a change too. */
    addr_db_set_private(ada, true);
    CHECK(!strcmp(addr_db_field(ada, ADDR_UID), ada_uid));
    CHECK(!strcmp(addr_db_field(ada, ADDR_REV), "20261124T153000Z"));
    g_fake_rtc = 0;
    CHECK(strstr(out, "Berg") == NULL);
    CHECK_EQ(addr_db_count(), 4);

    /* Damaged: read-only, never overwritten. */
    const char *bad = "BEGIN:VCARD\r\nN:Cut;Off\r\n";
    CHECK_EQ(fs_write_file(ADDR_FILE, bad, (int)strlen(bad)), 0);
    addr_db_load();
    CHECK(!addr_db_writable());
    CHECK(addr_db_save() < 0);

    /* Beaming: export one card byte for byte; import appends exactly one card. */
    CHECK_EQ(fs_write_file(ADDR_FILE, s_file, (int)strlen(s_file)), 0);
    CHECK_EQ(addr_db_load(), 4);
    static char card[2048];
    int n = addr_db_export(find("Okafor"), card, sizeof(card));
    CHECK(n > 0);
    card[n] = '\0';
    CHECK(!strncmp(card, "BEGIN:VCARD\r\nUID:", 17)); /* its new ID goes with it */
    CHECK_EQ(count(card, "UID:"), 1);
    char sent_uid[RECID_MAX];
    snprintf(sent_uid, sizeof(sent_uid), "%.36s", card + 17);
    CHECK(!strcmp(sent_uid, addr_db_field(find("Okafor"), ADDR_UID)));
    static char plain[2048];
    strcpy(plain, card);
    drop_lines(plain, "UID:");
    CHECK(!strncmp(plain, "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Okafor;", 30));
    CHECK(strstr(card, "PHOTO;ENCODING=b") && strstr(card, "X-CUSTOM:keep me\r\n"));
    CHECK(n >= 11 && !strcmp(card + n - 11, "END:VCARD\r\n"));
    CHECK(strstr(card, "Berg") == NULL);
    CHECK_EQ(addr_db_export(find("Okafor"), card, 40), -1); /* too small */
    card[n] = '\0';
    hal_fs_remove(ADDR_FILE);
    CHECK_EQ(addr_db_import(card, n), 0); /* no file yet */
    CHECK_EQ(addr_db_load(), 1);
    CHECK(!strcmp(addr_db_field(0, ADDR_FIRST), "Ada"));
    CHECK(!strcmp(addr_db_field(0, ADDR_MOBILE), "+1 555 0101"));
    const char *lf = "BEGIN:VCARD\nVERSION:3.0\nN:Lind;Eva\nEND:VCARD"; /* no final break */
    CHECK_EQ(addr_db_import(lf, (int)strlen(lf)), 0);
    CHECK_EQ(addr_db_load(), 2);
    CHECK(!strcmp(addr_db_field(1, ADDR_LAST), "Lind")); /* appended: last in the file */
    CHECK_EQ(addr_db_import(s_file, (int)strlen(s_file)), HAL_FS_EINVAL); /* four cards */
    CHECK_EQ(addr_db_import("hello\n", 6), HAL_FS_EINVAL);
    CHECK_EQ(addr_db_load(), 2);
    /* The same card received again: its UID is taken, so the copy gets a new one. */
    CHECK_EQ(addr_db_import(card, n), 0);
    CHECK_EQ(addr_db_load(), 3);
    CHECK(!strcmp(addr_db_field(0, ADDR_UID), sent_uid));
    CHECK(strcmp(addr_db_field(2, ADDR_UID), sent_uid) != 0);
    CHECK_EQ(strlen(addr_db_field(2, ADDR_UID)), RECID_LEN);
    CHECK(!strcmp(addr_db_field(2, ADDR_MOBILE), "+1 555 0101")); /* the rest as sent */

    /* A file with bare LF line ends: the added UID line ends in LF too. */
    const char *lf_file = "BEGIN:VCARD\nVERSION:3.0\nN:Lind;Eva\nEND:VCARD\n";
    CHECK_EQ(fs_write_file(ADDR_FILE, lf_file, (int)strlen(lf_file)), 0);
    CHECK_EQ(addr_db_load(), 1);
    CHECK_EQ(addr_db_save(), 0);
    CHECK(fs_read_file(ADDR_FILE, out, sizeof(out)) > 0);
    CHECK(!strncmp(out, "BEGIN:VCARD\nUID:", 16));
    CHECK(strstr(out, "\r") == NULL);
    CHECK(strstr(out, "\nVERSION:3.0\nN:Lind;Eva\nEND:VCARD\n"));

    TEST_MAIN_END();
}
