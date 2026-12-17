/* test_memo.c — Memo Pad storage: titles, PC-made files, numbering, big memos. */
#include <stdio.h>
#include <string.h>

#include "apps/memo/memo_db.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    CHECK(memo_db_init());
    char t[MEMO_TITLE_MAX];

    memo_title_of("\n  \n# Groceries \nmilk", t, sizeof(t));
    CHECK(!strcmp(t, "Groceries"));
    memo_title_of("", t, sizeof(t));
    CHECK(!strcmp(t, ""));
    memo_title_of("A very long first line that will not fit in the title", t, 10);
    CHECK(!strcmp(t, "A very lo"));

    CHECK_EQ(memo_db_load(), 0);

    /* Files a PC put there: CRLF endings, a non-numeric name, a non-memo file. */
    CHECK_EQ(fs_write_file(MEMO_DIR "/groceries.md", "## Shop\r\neggs\r\n", 15), 0);
    CHECK_EQ(fs_write_file(MEMO_DIR "/0007.md", "Seven\n", 6), 0);
    CHECK_EQ(fs_write_file(MEMO_DIR "/notes.txt", "not a memo", 10), 0);
    CHECK_EQ(memo_db_load(), 2);
    CHECK(!strcmp(memo_db_name(0), "0007.md")); /* sorted by name */

    /* A quick note: the next number after the folder's highest, in the loaded list too */
    CHECK_EQ(memo_db_add("Quick one"), 0);
    CHECK_EQ(memo_db_count(), 3);
    CHECK(!strcmp(memo_db_name(1), "0008.md"));
    CHECK(!strcmp(memo_db_title(1), "Quick one"));
    char qb[32];
    CHECK_EQ(fs_read_file(MEMO_DIR "/0008.md", qb, sizeof(qb)), 10); /* a final newline */
    CHECK(memo_db_add(" \n\t") < 0); /* blank: nothing */
    CHECK_EQ(memo_db_delete(1), 0);
    CHECK_EQ(memo_db_load(), 2);
    CHECK(!strcmp(memo_db_title(1), "Shop"));

    char buf[MEMO_TEXT_MAX];
    CHECK_EQ(memo_db_read(1, buf, sizeof(buf)), 12);
    CHECK(!strcmp(buf, "## Shop\neggs")); /* CRLF -> LF, final newline dropped */

    /* New memos take the next number after the largest numeric name. */
    int i = memo_db_save(-1, "Hello\nworld");
    CHECK(i >= 0);
    CHECK(!strcmp(memo_db_name(i), "0008.md"));
    CHECK_EQ(memo_db_count(), 3);
    CHECK_EQ(fs_read_file(MEMO_DIR "/0008.md", buf, sizeof(buf)), 12);
    CHECK(!strcmp(buf, "Hello\nworld\n"));

    /* Editing keeps the file name; the title follows the text. */
    i = memo_db_save(i, "Goodbye");
    CHECK(!strcmp(memo_db_name(i), "0008.md"));
    CHECK(!strcmp(memo_db_title(i), "Goodbye"));

    /* Saving blank text deletes the memo. */
    CHECK_EQ(memo_db_save(i, "  \n "), -1);
    CHECK_EQ(memo_db_count(), 2);
    CHECK(!fs_exists(MEMO_DIR "/0008.md"));
    CHECK_EQ(memo_db_save(-1, ""), -1); /* a blank new memo is never written */
    CHECK_EQ(memo_db_count(), 2);

    /* Titles and marks are read when first wanted: saving a memo not looked at yet keeps its
     * mark, adding one leaves the others' titles right, and a new scan starts afresh. */
    CHECK_EQ(fs_write_file(MEMO_DIR "/0003.md", MEMO_PRIVATE_MARK "\nThree\n", 23), 0);
    CHECK_EQ(memo_db_load(), 3);
    i = memo_db_save(-1, "Newest");
    CHECK_EQ(i, 2);
    CHECK_EQ(memo_db_save(0, "Three again"), 0);
    CHECK(memo_db_private(0) && !memo_db_private(1) && !memo_db_private(2));
    CHECK(!strcmp(memo_db_title(0), "Three again"));
    CHECK(!strcmp(memo_db_title(1), "Seven"));
    CHECK(!strcmp(memo_db_title(2), "Newest"));
    CHECK(!strcmp(memo_db_title(3), "Shop"));
    CHECK_EQ(fs_write_file(MEMO_DIR "/0007.md", "Changed\n", 8), 0);
    CHECK_EQ(memo_db_load(), 4);
    CHECK(!strcmp(memo_db_title(1), "Changed") && memo_db_private(0));
    CHECK_EQ(memo_db_delete(2), 0);
    CHECK_EQ(memo_db_delete(0), 0);
    CHECK_EQ(memo_db_load(), 2);

    /* A memo too big for the editor reports ENOSPC (the app shows it read-only). */
    static char big[MEMO_TEXT_MAX + 100];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    CHECK_EQ(fs_write_file(MEMO_DIR "/big.md", big, (int)strlen(big)), 0);
    memo_db_load();
    CHECK_EQ(memo_db_read(1, buf, sizeof(buf)), HAL_FS_ENOSPC);
    CHECK_EQ((int)strlen(buf), MEMO_TEXT_MAX - 1);

    /* Delete. */
    CHECK_EQ(memo_db_delete(1), 0);
    CHECK(!fs_exists(MEMO_DIR "/big.md"));
    CHECK_EQ(memo_db_load(), 2);

    /* The list holds MEMO_MAX memos: more files are left out, and a new memo is refused. */
    for (int k = 0; k < MEMO_MAX; k++) {
        char name[64];
        snprintf(name, sizeof(name), MEMO_DIR "/f%05d.md", k);
        CHECK_EQ(fs_write_file(name, "x\n", 2), 0);
    }
    CHECK_EQ(memo_db_load(), MEMO_MAX);
    CHECK(memo_db_save(-1, "one too many") < 0);

    TEST_MAIN_END();
}
