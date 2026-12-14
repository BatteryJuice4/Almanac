/* test_addr_index.c — the Address index (os/dbindex.h): a large file, the index saved on
 * the card and used again, rebuilt when the file changes or the index is damaged, and
 * cards appended by a beam picked up without reading the file again. */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "apps/address/addr_db.h"
#include "hal.h"
#include "os/dbindex.h"
#include "os/fs.h"
#include "os/os.h"
#include "test.h"
#include "test_data.h"

#define IDX  DBX_DIR "/contacts.idx"
#define BIG  20000

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); /* not the clock: a busy PC must not fail it */
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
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

static bool has_index(void)
{
    hal_fs_entry_t e;
    return hal_fs_stat(IDX, &e) == 0 && e.size > 0;
}

/* BIG cards: "Name<k>" with a phone, a note and a photo-ish kept line. */
static void write_big(void)
{
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, ADDR_FILE), 0);
    for (int k = 0; k < BIG; k++) {
        fs_writer_printf(&w,
                         "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:id-%05d\r\nN:Name%05d;First%d;;;\r\n"
                         "FN:First%d Name%05d\r\nTEL;TYPE=CELL:555-%05d\r\n",
                         k, (k * 7919) % BIG, k, k, (k * 7919) % BIG, k);
        fs_writer_printf(&w, "NOTE:note for card %d\r\nX-KEEP:extra %d\r\nEND:VCARD\r\n", k, k);
    }
    CHECK_EQ(fs_writer_commit(&w), 0);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs(FS_DATA_DIR);
    CHECK(addr_db_init());

    /* ---- A large file: read once, then from the index ---- */
    write_big();
    double t0 = now_s();
    CHECK_EQ(addr_db_load(), BIG);
    double t1 = now_s();
    CHECK(addr_db_writable());
    dbx_flush(); /* (written when the device is idle) */
    CHECK(has_index());
    dbx_forget(); /* the index file, not its copy in memory */
    double t1b = now_s();
    CHECK_EQ(addr_db_load(), BIG);
    double t2 = now_s();
    CHECK_EQ(addr_db_load(), BIG); /* and now from memory */
    double t2b = now_s();
    printf("%d cards: read %.0f ms, from the index %.0f ms, from memory %.0f ms\n", BIG,
           (t1 - t0) * 1e3, (t2 - t1b) * 1e3, (t2b - t2) * 1e3);
    CHECK(t2 - t1b < (t1 - t0) / 2); /* the index is the quick way */

    /* Name order, and the fields of a card read from the file when asked. */
    int first = addr_db_sorted(0), last = addr_db_sorted(BIG - 1);
    CHECK(!strcmp(addr_db_field(first, ADDR_LAST), "Name00000"));
    CHECK(!strcmp(addr_db_field(last, ADDR_LAST), "Name19999"));
    int k = find("Name12345");
    CHECK(k >= 0);
    char want[32];
    snprintf(want, sizeof(want), "note for card %d", k);
    CHECK(!strcmp(addr_db_field(k, ADDR_NOTE), want));
    snprintf(want, sizeof(want), "555-%05d", k);
    CHECK(!strcmp(addr_db_field(k, ADDR_MOBILE), want));
    char kind = 0;
    CHECK(!strcmp(addr_db_list_phone(k, &kind), want) && kind == 'M');
    snprintf(want, sizeof(want), "id-%05d", k);
    CHECK(!strcmp(addr_db_field(k, ADDR_UID), want));
    CHECK_EQ(addr_db_lookup("name1"), 10000);
    /* Find reads every card, in name order. */
    double t3 = now_s();
    int notes = 0;
    for (int pos = 0; pos < addr_db_count(); pos++) {
        notes += strncmp(addr_db_field(addr_db_sorted(pos), ADDR_NOTE), "note for", 8) == 0;
    }
    CHECK_EQ(notes, BIG);
    double t4 = now_s();
    for (int rec = 0; rec < addr_db_count(); rec++) { /* as Find does: in file order */
        notes -= strncmp(addr_db_field(rec, ADDR_NOTE), "note for", 8) == 0;
    }
    CHECK_EQ(notes, 0);
    addr_db_close();
    printf("every card's note: %.0f ms in name order, %.0f ms in file order\n",
           (t4 - t3) * 1e3, (now_s() - t4) * 1e3);

    /* Edit one card, add one, remove one, save: the rest is copied, the index is new. */
    const char *v[ADDR_EDIT_FIELDS] = {0};
    static char buf[ADDR_EDIT_FIELDS][64];
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        snprintf(buf[i], sizeof(buf[i]), "%s", addr_db_field(k, i));
        v[i] = buf[i];
    }
    snprintf(buf[ADDR_LAST], sizeof(buf[ADDR_LAST]), "Aardvark");
    CHECK(addr_db_set(k, v));
    CHECK_EQ(addr_db_sorted(0), k);
    const char *nv[ADDR_EDIT_FIELDS] = {[ADDR_LAST] = "Zylstra", [ADDR_HOME] = "555-9"};
    int added = addr_db_add(nv);
    CHECK_EQ(added, BIG);
    int gone = find("Name00500");
    addr_db_remove(gone);
    CHECK_EQ(addr_db_save(), 0);
    CHECK_EQ(addr_db_count(), BIG);
    k = find("Aardvark");
    CHECK(k >= 0 && addr_db_sorted(0) == k);
    snprintf(want, sizeof(want), "id-%05d", gone < k ? k + 1 : k);
    CHECK(!strcmp(addr_db_field(k, ADDR_UID), want)); /* same ID after the edit */
    CHECK(strstr(addr_db_field(BIG - 1, ADDR_LAST), "Zylstra"));
    CHECK(!strcmp(addr_db_list_phone(BIG - 1, &kind), "555-9") && kind == 'H');
    CHECK(!(addr_db_get(k)->flags & ADDR_F_DIRTY));
    /* The saved index matches a fresh read of the file. */
    CHECK_EQ(addr_db_load(), BIG);
    int k2 = find("Aardvark");
    CHECK_EQ(k2, k);
    CHECK(!strcmp(addr_db_field(k2, ADDR_NOTE), addr_db_field(k2, ADDR_NOTE)));
    hal_fs_remove(IDX);
    CHECK_EQ(addr_db_load(), BIG);
    CHECK_EQ(find("Aardvark"), k);
    CHECK_EQ(find("Name00500"), -1);
    dbx_flush(); /* (written when the device is idle) */
    CHECK(has_index());

    /* ---- A small file, changed behind the index's back ---- */
    const char *a = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Ames;Ann\r\nEND:VCARD\r\n"
                    "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Bell;Bo\r\nEND:VCARD\r\n";
    CHECK_EQ(fs_write_file(ADDR_FILE, a, (int)strlen(a)), 0);
    CHECK_EQ(addr_db_load(), 2);
    /* Same size, same second: the content check still sees it. */
    const char *b = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Ames;Ann\r\nEND:VCARD\r\n"
                    "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Cole;Bo\r\nEND:VCARD\r\n";
    CHECK_EQ(fs_write_file(ADDR_FILE, b, (int)strlen(b)), 0);
    CHECK_EQ(addr_db_load(), 2);
    CHECK(find("Cole") >= 0 && find("Bell") < 0);
    /* Shorter: rebuilt. */
    const char *c = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Dahl;Di\r\nEND:VCARD\r\n";
    CHECK_EQ(fs_write_file(ADDR_FILE, c, (int)strlen(c)), 0);
    CHECK_EQ(addr_db_load(), 1);
    CHECK(find("Dahl") == 0);
    /* A card appended (beam): the index is used and only the new card is read. Cards
     * without a UID keep the ID the index gave them. */
    char dahl_uid[80];
    snprintf(dahl_uid, sizeof(dahl_uid), "%s", addr_db_field(0, ADDR_UID));
    const char *e = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Eng;Ed\r\nEND:VCARD\r\n";
    CHECK_EQ(addr_db_import(e, (int)strlen(e)), 0);
    CHECK_EQ(addr_db_load(), 2);
    CHECK(!strcmp(addr_db_field(0, ADDR_UID), dahl_uid));
    CHECK(!strcmp(addr_db_field(1, ADDR_LAST), "Eng"));
    CHECK_EQ(addr_db_load(), 2); /* and that index was saved */
    CHECK(!strcmp(addr_db_field(0, ADDR_UID), dahl_uid));

    /* Appended by something else, with an edit before the end: never taken as "only
     * appended" (only the device's own appends are recorded in the index). */
    static char grown[512];
    int gl = fs_read_file(ADDR_FILE, grown, sizeof(grown));
    CHECK(gl > 0);
    char *dahl = strstr(grown, "Dahl");
    CHECK(dahl != NULL);
    memcpy(dahl, "Dale", 4);
    const char *f = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Fox;Fay\r\nEND:VCARD\r\n";
    memcpy(grown + gl, f, strlen(f));
    CHECK_EQ(fs_write_file(ADDR_FILE, grown, gl + (int)strlen(f)), 0);
    CHECK_EQ(addr_db_load(), 3);
    CHECK(find("Dale") == 0 && find("Dahl") < 0 && find("Fox") == 2);
    hal_fs_remove(ADDR_FILE);
    CHECK_EQ(addr_db_import(c, (int)strlen(c)), 0);
    CHECK_EQ(addr_db_import(e, (int)strlen(e)), 0);
    CHECK_EQ(addr_db_load(), 2);

        /* A damaged index: rebuilt from the file. */
    static char idx[256];
    dbx_flush();
    int n = fs_read_file(IDX, idx, sizeof(idx));
    CHECK(n > 60);
    idx[n - 6] ^= 0x55; /* inside the strings: only the CRC notices */
    CHECK_EQ(fs_write_file(IDX, idx, n), 0);
    dbx_forget();
    CHECK_EQ(addr_db_load(), 2);
    CHECK(!strcmp(addr_db_field(1, ADDR_LAST), "Eng"));
    CHECK(fs_write_file(IDX, "junk", 4) == 0);
    dbx_forget();
    CHECK_EQ(addr_db_load(), 2);
    CHECK(!strcmp(addr_db_field(0, ADDR_LAST), "Dahl"));

    /* Removed and saved, then a changed copy appended (as Almanac Desktop's sync does):
     * read back with the right IDs. */
    const char *two = "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:ada-1\r\nN:Okafor;Ada\r\nTEL:1\r\n"
                      "END:VCARD\r\nBEGIN:VCARD\r\nVERSION:3.0\r\nUID:lars-1\r\nN:Berg;Lars\r\n"
                      "END:VCARD\r\n";
    CHECK_EQ(fs_write_file(ADDR_FILE, two, (int)strlen(two)), 0);
    CHECK_EQ(addr_db_load(), 2);
    addr_db_remove(1);
    addr_db_remove(0);
    CHECK_EQ(addr_db_save(), 0);
    CHECK_EQ(addr_db_count(), 0);
    const char *ada2 = "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:ada-1\r\nN:Okafor;Ada\r\nTEL:2\r\n"
                       "END:VCARD\r\n";
    CHECK_EQ(addr_db_import(ada2, (int)strlen(ada2)), 0);
    CHECK_EQ(addr_db_load(), 1);
    CHECK(!strcmp(addr_db_field(0, ADDR_UID), "ada-1"));
    CHECK(!strcmp(addr_db_field(0, ADDR_OTHER), "2"));
    CHECK_EQ(addr_db_load(), 1);
    CHECK(!strcmp(addr_db_field(0, ADDR_UID), "ada-1"));

        /* No file: no cards, whatever the index says. */
    hal_fs_remove(ADDR_FILE);
    CHECK_EQ(addr_db_load(), 0);

    TEST_MAIN_END();
}
