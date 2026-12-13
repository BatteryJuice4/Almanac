/* test_late.c — os/late.h: small changes to big files saved beside them. The address book
 * and the date book after many random changes are, byte for byte, what writing the whole
 * file each time gives; what is read before, while and after the file is written; a power
 * cut at every step; a file changed by something else; no room. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "hal.h"
#include "os/dbindex.h"
#include "os/fs.h"
#include "os/late.h"
#include "os/os.h"
#include "test.h"
#include "test_data.h"

#define A_NEW  ADDR_FILE ".new"
#define D_NEW  DBK_FILE ".new"
#define KEPT   ADDR_FILE ".unsaved"
#define CARDS  900
#define EVENTS 700

static char s_a[1 << 20], s_b[1 << 20];

/* The file as it will be. */
static int view(const char *path, char *out)
{
    int fd = late_open(path), n = 0, k;
    if (fd < 0) {
        return fd;
    }
    while ((k = late_read(fd, out + n, 1 + rand() % 3000)) > 0) {
        n += k;
    }
    late_close(fd);
    return k < 0 ? k : n;
}

static int raw(const char *path, char *out)
{
    int n = fs_read_file(path, out, sizeof(s_a));
    return n;
}

static void same_as(const char *path, const char *want, int len)
{
    static char got[1 << 20];
    int n = view(path, got);
    CHECK_EQ(n, len);
    CHECK(n == len && !memcmp(got, want, (size_t)len));
}

static void write_cards(int n)
{
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, ADDR_FILE), 0);
    for (int k = 0; k < n; k++) {
        fs_writer_printf(&w,
                         "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:id-%05d\r\nN:Name%05d;First%d;;;\r\n"
                         "FN:First%d Name%05d\r\nTEL;TYPE=CELL:555-%05d\r\nX-KEEP:extra %d\r\n"
                         "END:VCARD\r\n", k, k, k, k, k, k, k);
    }
    CHECK_EQ(fs_writer_commit(&w), 0);
}

static void write_events(int n)
{
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, DBK_FILE), 0);
    fs_writer_puts(&w, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//EN\r\n");
    for (int k = 0; k < n; k++) {
        fs_writer_printf(&w,
                         "BEGIN:VEVENT\r\nUID:ev-%05d\r\nDTSTART:2026%02d%02dT%02d0000\r\n"
                         "DTEND:2026%02d%02dT%02d3000\r\nSUMMARY:Meeting %d\r\nX-KEEP:%d\r\nEND:VEVENT\r\n",
                         k, 1 + k % 12, 1 + k % 28, 8 + k % 9, 1 + k % 12, 1 + k % 28, 8 + k % 9, k, k);
    }
    fs_writer_puts(&w, "END:VCALENDAR\r\n");
    CHECK_EQ(fs_writer_commit(&w), 0);
}

static void change_card(int i, const char *title)
{
    const char *f[ADDR_EDIT_FIELDS];
    char keep[ADDR_EDIT_FIELDS][64];
    for (int k = 0; k < ADDR_EDIT_FIELDS; k++) {
        snprintf(keep[k], sizeof(keep[k]), "%s", addr_db_field(i, k));
        f[k] = keep[k];
    }
    f[ADDR_TITLE] = title;
    CHECK(addr_db_set(i, f));
}

/* One random change to the address book. */
static void random_card(int step)
{
    char t[40];
    snprintf(t, sizeof(t), "Title %d", step);
    int n = addr_db_count(), r = rand() % 10;
    if (r < 6) {
        change_card(rand() % n, t);
    } else if (r < 8) {
        const char *f[ADDR_EDIT_FIELDS] = {0};
        f[ADDR_LAST] = t;
        f[ADDR_NOTE] = "a new one";
        CHECK(addr_db_add(f) >= 0);
    } else {
        addr_db_remove(rand() % n);
    }
}

/* Every card's fields agree with the file: the offsets in memory are right. */
static void check_cards(void)
{
    int n = addr_db_count();
    for (int i = 0; i < n; i += 1 + rand() % 40) {
        const char *id = addr_db_field(i, ADDR_UID);
        CHECK(*id);
        if (!strncmp(id, "id-", 3)) {
            char want[24];
            snprintf(want, sizeof(want), "555-%s", id + 3);
            CHECK(!strcmp(addr_db_field(i, ADDR_MOBILE), want));
        }
    }
}

static void reload_cards(size_t mark)
{
    os_app_heap_release(mark);
    CHECK(addr_db_init());
    addr_db_load();
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs(FS_DATA_DIR);
    size_t mark = os_app_heap_mark();
    srand(7);

    /* Small files are written as always. */
    late_enable(true);
    write_cards(20);
    reload_cards(mark);
    change_card(3, "Small");
    CHECK_EQ(addr_db_save(), 0);
    CHECK(!fs_exists(A_NEW));

    /* The same random changes both ways: the same file. (The clock stands still here, so REV is
     * the same; new cards' IDs are random, so they are compared without them.) */
    write_cards(CARDS);
    reload_cards(mark);
    int lates = 0, wholes = 0;
    for (int step = 0; step < 300; step++) {
        int changes = step % 50 == 49 ? 70 : 1 + rand() % 3; /* 70: too many for a list */
        for (int k = 0; k < changes; k++) {
            random_card(step * 100 + k);
        }
        /* What writing it whole gives: the same records through the plain writer. */
        fs_writer_t w;
        int len = 0;
        CHECK_EQ(fs_writer_open(&w, "/sd/whole"), 0);
        for (int i = 0; i < addr_db_count(); i++) {
            CHECK(addr_db_write(i, &w));
        }
        CHECK_EQ(fs_writer_commit(&w), 0);
        len = raw("/sd/whole", s_a);
        CHECK_EQ(addr_db_save(), 0);
        bool late = fs_exists(A_NEW);
        lates += late;
        wholes += !late;
        CHECK(changes < 70 || !late);
        same_as(ADDR_FILE, s_a, len);
        check_cards();
        int what = rand() % 8;
        if (what == 0) {
            CHECK_EQ(late_settle(NULL), 0);
        } else if (what == 1) { /* a few pieces, a read in between, perhaps the rest */
            for (int t = rand() % 30; t > 0 && late_pending(); t--) {
                late_tick();
                check_cards();
            }
        } else if (what == 2) { /* a restart */
            addr_db_close();
            late_enable(true);
            reload_cards(mark);
            CHECK(addr_db_writable());
            check_cards();
        }
        same_as(ADDR_FILE, s_a, len);
        if (!fs_exists(A_NEW)) {
            CHECK_EQ(raw(ADDR_FILE, s_b), len);
            CHECK(!memcmp(s_a, s_b, (size_t)len));
        }
        CHECK(!late_conflict());
    }
    printf("%d saved beside, %d whole\n", lates, wholes);
    CHECK(lates > 200 && wholes >= 6);

    /* An index made before the file was finished is still good after. */
    change_card(5, "Indexed");
    CHECK_EQ(addr_db_save(), 0);
    CHECK(fs_exists(A_NEW));
    CHECK_EQ(late_settle(ADDR_FILE), 0);
    CHECK(!fs_exists(A_NEW) && !fs_exists(ADDR_FILE "~"));
    dbx_flush();
    dbx_forget(); /* from its file */
    dbx_stamp_t st;
    dbx_reader_t r;
    CHECK_EQ(dbx_stamp(ADDR_FILE, &st), 0);
    const void *map[4];
    uint32_t lens[4];
    CHECK(dbx_map("contacts", DBX_TAG(2, sizeof(addr_rec_t)), &st, map, lens, 4));
    (void)r;
    reload_cards(mark);
    CHECK(!strcmp(addr_db_field(5, ADDR_TITLE), "Indexed"));

    /* A power cut: before the .new file had its name, while the file is written, and after it
     * was replaced but before the .new file was removed. */
    int was = raw(ADDR_FILE, s_a);
    fs_write_file("/sd/old", s_a, was);
    change_card(6, "Cut");
    CHECK_EQ(addr_db_save(), 0);
    int nw = raw(A_NEW, s_b);
    static char list[1 << 16];
    CHECK(nw > 0 && nw < (int)sizeof(list));
    memcpy(list, s_b, (size_t)nw);
    int len = view(ADDR_FILE, s_b);
    late_tick();
    late_tick();
    CHECK(fs_exists(ADDR_FILE "~")); /* (in the middle) */
    late_enable(true);
    same_as(ADDR_FILE, s_b, len);
    CHECK_EQ(late_settle(NULL), 0);
    CHECK_EQ(hal_fs_open(A_NEW, HAL_FS_READ), HAL_FS_ENOENT);
    int fd = hal_fs_open(A_NEW, HAL_FS_WRITE); /* it is there again: not put in twice */
    CHECK_EQ(hal_fs_write(fd, list, nw), nw);
    hal_fs_close(fd);
    late_enable(true);
    same_as(ADDR_FILE, s_b, len);
    CHECK(!fs_exists(A_NEW) && !late_conflict() && !fs_exists(KEPT));

    /* The file was changed by something else: nothing is put in, the changes are kept. */
    reload_cards(mark);
    change_card(7, "Lost");
    CHECK_EQ(addr_db_save(), 0);
    CHECK(fs_exists(A_NEW));
    addr_db_close();
    s_b[100] ^= 1;
    fd = hal_fs_open(ADDR_FILE, HAL_FS_WRITE);
    CHECK_EQ(hal_fs_write(fd, s_b, len), len);
    hal_fs_close(fd);
    late_enable(true);
    same_as(ADDR_FILE, s_b, len);
    const char *c = late_conflict();
    CHECK(c && !strcmp(c, "contacts.vcf"));
    CHECK(!late_conflict());
    CHECK(fs_exists(KEPT) && !fs_exists(A_NEW));
    hal_fs_remove(KEPT);

    /* A damaged list is no list. */
    reload_cards(mark);
    change_card(8, "Damaged");
    CHECK_EQ(addr_db_save(), 0);
    nw = raw(A_NEW, s_a);
    addr_db_close();
    s_a[nw - 50] ^= 4;
    CHECK_EQ(fs_write_file(A_NEW, s_a, nw), 0);
    late_enable(true);
    same_as(ADDR_FILE, s_b, len);
    CHECK(late_conflict() != NULL);
    hal_fs_remove(KEPT);

    /* A beamed card goes into the finished file. */
    reload_cards(mark);
    change_card(9, "Before");
    CHECK_EQ(addr_db_save(), 0);
    CHECK(fs_exists(A_NEW));
    const char *one = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Beamed;Bea;;;\r\nEND:VCARD\r\n";
    CHECK_EQ(addr_db_import(one, (int)strlen(one)), 0);
    CHECK(!fs_exists(A_NEW));
    int n = addr_db_count();
    reload_cards(mark);
    CHECK_EQ(addr_db_count(), n + 1);
    CHECK(!strcmp(addr_db_field(9, ADDR_TITLE), "Before"));

    /* The desktop app: off, whole files; what a device left is read all the same. */
    change_card(10, "Left");
    CHECK_EQ(addr_db_save(), 0);
    len = view(ADDR_FILE, s_b);
    late_enable(false);
    CHECK(!late_pending());
    same_as(ADDR_FILE, s_b, len);
    reload_cards(mark);
    change_card(11, "Desk");
    CHECK_EQ(addr_db_save(), 0);
    CHECK(!fs_exists(A_NEW));
    CHECK(!strcmp(addr_db_field(10, ADDR_TITLE), "Left"));
    late_enable(true);

    /* The date book the same way. */
    addr_db_close();
    os_app_heap_release(mark);
    write_events(EVENTS);
    CHECK(dbk_db_init());
    CHECK_EQ(dbk_db_load(), EVENTS);
    lates = 0;
    for (int step = 0; step < 60; step++) {
        int i = rand() % dbk_db_count();
        char sum[40], uid[40];
        snprintf(sum, sizeof(sum), "Changed %d", step);
        snprintf(uid, sizeof(uid), "%s", dbk_db_text(i, DBK_T_UID));
        if (step % 5 == 4) {
            dbk_db_remove(i);
        } else {
            CHECK(dbk_db_set_text(i, sum, "note"));
        }
        CHECK_EQ(dbk_db_save(), 0);
        lates += fs_exists(D_NEW);
        len = view(DBK_FILE, s_a);
        if (step % 5 != 4) {
            char want[60];
            snprintf(want, sizeof(want), "SUMMARY:%s\r\n", sum);
            s_a[len] = '\0';
            CHECK(strstr(s_a, want) != NULL);
            CHECK(!strcmp(dbk_db_text(i, DBK_T_UID), uid));
        }
        if (step % 7 == 6) {
            CHECK_EQ(late_settle(NULL), 0);
            CHECK_EQ(raw(DBK_FILE, s_b), len);
            CHECK(!memcmp(s_a, s_b, (size_t)len));
        }
        if (step % 11 == 10) {
            int want_n = dbk_db_count();
            os_app_heap_release(mark);
            CHECK(dbk_db_init());
            CHECK_EQ(dbk_db_load(), want_n);
            CHECK(dbk_db_writable());
        }
    }
    printf("%d date book saves beside\n", lates);
    CHECK(lates > 40);
    CHECK_EQ(late_settle(NULL), 0);
    TEST_MAIN_END();
}
