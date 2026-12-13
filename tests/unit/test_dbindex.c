/* test_dbindex.c — os/dbindex.c's copies in memory: used while the source and the index
 * file are unchanged, checked (a damaged copy falls back to the file), the oldest copy
 * dropped when the area is full, appends, and an area holding garbage at start. */
#include <string.h>

#include "hal.h"
#include "os/dbindex.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

#define SRC FS_DATA_DIR "/src.txt"
#define BIGPART (1019u * 1024u) /* (the area keeps 8 KB of its 2 MB for copying: dbx_scratch) */

static char s_big[BIGPART], s_got[BIGPART];

static void put_src(const char *text)
{
    CHECK_EQ(fs_write_file(SRC, text, (int)strlen(text)), 0);
}

static void save(const char *name, uint32_t len, char fill)
{
    dbx_stamp_t st;
    CHECK_EQ(dbx_stamp(SRC, &st), 0);
    memset(s_big, fill, len);
    dbx_part_t p[] = {{"head", 4}, {s_big, len}};
    CHECK_EQ(dbx_save(name, 7, &st, p, 2), 0);
}

/* Opens and reads `name`: 1 from memory, 0 from the file, -1 not usable. */
static int load(const char *name, uint32_t len, char fill, uint32_t *grown)
{
    dbx_stamp_t st;
    dbx_reader_t r;
    if (dbx_stamp(SRC, &st) < 0 || dbx_open(&r, name, 7, &st) < 0) {
        return -1;
    }
    int from_mem = r.mem != NULL;
    char h[4];
    bool ok = r.n == 2 && r.lens[1] == len && dbx_read(&r, h, 4) == 0 && !memcmp(h, "head", 4) &&
              dbx_read(&r, s_got, len) == 0;
    ok = dbx_close(&r) && ok;
    for (uint32_t i = 0; ok && i < len; i++) {
        ok = s_got[i] == fill;
    }
    if (grown) {
        *grown = r.grown_from;
    }
    return ok ? from_mem : -1;
}

/* The memory area itself. */
static uint8_t *area(size_t *cap)
{
    return hal_index_cache(cap);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs(FS_DATA_DIR);
    size_t cap;
    uint8_t *garbage = area(&cap); /* first: cap is set by the call (argument order) */
    memset(garbage, 0xa5, cap);    /* garbage, as after power-up */
    put_src("one\n");

    /* Saved: then read from memory, as long as the source is the same. */
    save("a", 8000, 'x');
    CHECK_EQ(load("a", 8000, 'x', NULL), 1);
    CHECK_EQ(load("a", 8000, 'x', NULL), 1);
    put_src("two\n");
    CHECK_EQ(load("a", 8000, 'x', NULL), -1); /* the file has changed */
    save("a", 8000, 'y');
    dbx_forget();
    CHECK_EQ(load("a", 8000, 'y', NULL), 0); /* from the file, kept in memory as read */
    CHECK_EQ(load("a", 8000, 'y', NULL), 1);

    /* Only while the index file exists. */
    hal_fs_remove(DBX_DIR "/a.idx");
    CHECK_EQ(load("a", 8000, 'y', NULL), -1);
    save("a", 8000, 'y');

    /* A damaged copy: noticed by its CRC, then the file is used. */
    uint8_t *m = area(&cap);
    uint8_t *hit = NULL;
    for (size_t i = 0; !hit && i + 5 < cap; i++) {
        hit = !memcmp(m + i, "heady", 5) ? m + i + 4 : NULL; /* the first data byte */
    }
    CHECK(hit != NULL);
    *hit = 'z';
    CHECK_EQ(load("a", 8000, 'y', NULL), -1); /* (the database then reads its source) */
    CHECK_EQ(load("a", 8000, 'y', NULL), 0);
    CHECK_EQ(load("a", 8000, 'y', NULL), 1);

    /* Full: the oldest copy goes. Two 1,019 KB indexes fit in 2 MB, with an 8 KB one they do not. */
    save("b", BIGPART, 'b');
    save("c", BIGPART, 'c');
    CHECK_EQ(load("c", BIGPART, 'c', NULL), 1);
    CHECK_EQ(load("b", BIGPART, 'b', NULL), 1);
    CHECK_EQ(load("a", 8000, 'y', NULL), 0); /* dropped; reading it drops "b" in turn */
    CHECK_EQ(load("c", BIGPART, 'c', NULL), 1);
    CHECK_EQ(load("b", BIGPART, 'b', NULL), 0);

    /* Appended by the device: the copy follows the source. */
    dbx_stamp_t before;
    CHECK_EQ(dbx_stamp(SRC, &before), 0);
    put_src("two\nthree\n");
    dbx_appended("a", 7, &before, SRC);
    uint32_t grown = 0;
    CHECK_EQ(load("a", 8000, 'y', &grown), 1);
    CHECK_EQ(grown, 4u);
    dbx_forget();
    CHECK_EQ(load("a", 8000, 'y', &grown), 0);
    CHECK_EQ(grown, 4u);

    /* Saved for later: usable at once, the file written a piece at a time. */
    hal_fs_entry_t fe;
    dbx_stamp_t st;
    CHECK_EQ(dbx_stamp(SRC, &st), 0);
    memset(s_big, 'l', 100000);
    dbx_part_t lp[] = {{"head", 4}, {s_big, 100000}};
    CHECK(!dbx_pending());
    CHECK_EQ(dbx_save_later("late", 7, &st, lp, 2), 0);
    CHECK(dbx_pending());
    CHECK_EQ(load("late", 100000, 'l', NULL), 1);
    CHECK(hal_fs_stat(DBX_DIR "/late.idx", &fe) < 0);
    dbx_tick();
    CHECK(dbx_pending() && hal_fs_stat(DBX_DIR "/late.idx", &fe) < 0);
    memset(s_big, 'm', 100000); /* saved again meanwhile: that one is written */
    CHECK_EQ(dbx_save_later("late", 7, &st, lp, 2), 0);
    int ticks = 0;
    while (dbx_pending() && ticks < 100) {
        dbx_tick();
        ticks++;
    }
    CHECK_EQ(ticks, 13); /* 100,004 bytes, 8 KB each */
    CHECK_EQ(load("late", 100000, 'm', NULL), 1);
    dbx_forget();
    CHECK_EQ(load("late", 100000, 'm', NULL), 0);
    /* Records appended before its file was written: the file says so. */
    CHECK_EQ(dbx_save_later("late", 7, &st, lp, 2), 0);
    put_src("two\nthree\nfour\n");
    dbx_appended("late", 7, &st, SRC);
    CHECK(dbx_pending());
    CHECK_EQ(load("late", 100000, 'm', &grown), 1);
    CHECK_EQ(grown, 10u);
    dbx_forget();
    CHECK(!dbx_pending());
    CHECK_EQ(load("late", 100000, 'm', &grown), 0);
    CHECK_EQ(grown, 10u);
    /* Where the parts are: from the card, then from memory; not once the source changed. */
    CHECK_EQ(dbx_stamp(SRC, &st), 0);
    CHECK_EQ(dbx_save_later("late", 7, &st, lp, 2), 0);
    const void *part[2];
    uint32_t len[2];
    for (int round = 0; round < 2; round++) {
        dbx_forget();
        CHECK(dbx_map("late", 7, &st, part, len, 2));
        CHECK(len[0] == 4 && !memcmp(part[0], "head", 4) && len[1] == 100000);
        CHECK(!memcmp(part[1], s_big, 100000));
        CHECK(dbx_map("late", 7, &st, part, len, 2) && !memcmp(part[1], s_big, 100000));
    }
    CHECK(!dbx_map("late", 7, &st, part, len, 1));
    st.size++;
    CHECK(!dbx_map("late", 7, &st, part, len, 2));
    /* No room for a copy: the file at once. */
    CHECK_EQ(dbx_stamp(SRC, &st), 0);
    static char huge[2200u * 1024u];
    dbx_part_t hp[] = {{"head", 4}, {huge, sizeof(huge)}};
    CHECK_EQ(dbx_save_later("huge", 7, &st, hp, 2), 0);
    CHECK(!dbx_pending() && hal_fs_stat(DBX_DIR "/huge.idx", &fe) == 0);
    save("c", BIGPART, 'c');

    /* Dropped: gone from memory and the card. */
    dbx_drop("c");
    CHECK_EQ(load("c", BIGPART, 'c', NULL), -1);

    TEST_MAIN_END();
}
