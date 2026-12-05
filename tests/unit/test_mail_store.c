/* test_mail_store.c — os/mail_store.c: listing a box (from headers, then from the index,
 * noticing files added, changed and removed), numbering, moving, Trash, and the Inbox's
 * state.json (unseen marks, queued changes). */
#include <string.h>

#include "os/mail_store.h"
#include "test.h"
#include "test_data.h"

#define STREQ(a, b) CHECK(!strcmp((a), (b)))

static char g_scratch[8192];
static char g_text[MSTORE_STATE_TEXT_MAX];

static void put_msg(int box, const char *file, const char *from, const char *subject,
                    const char *date)
{
    char path[HAL_FS_PATH_MAX], dir[HAL_FS_PATH_MAX], text[512];
    mstore_path("test", box, NULL, dir, sizeof(dir));
    fs_mkdirs(dir);
    mstore_path("test", box, file, path, sizeof(path));
    int n = snprintf(text, sizeof(text),
                     "From: %s\r\nTo: Me <me@x.org>\r\nSubject: %s\r\nDate: %s\r\n\r\nHello\r\n",
                     from, subject, date);
    CHECK_EQ(fs_write_file(path, text, n), 0);
}

static void test_paths(void)
{
    char p[HAL_FS_PATH_MAX];
    CHECK_EQ(mstore_path("home", MBOX_SENT, "3.eml", p, sizeof(p)), 0);
    STREQ(p, "/sd/PDA/mail/home/Sent/3.eml");
    CHECK(mstore_acct_id_ok("fast-mail2"));
    CHECK(!mstore_acct_id_ok("Fast"));
    CHECK(!mstore_acct_id_ok(""));
    CHECK(!mstore_acct_id_ok("../x"));
    CHECK(!mstore_acct_id_ok("abcdefghijklmnopq")); /* 17 */
}

static void test_list(void)
{
    static mstore_msg_t list[8];
    /* A box that isn't there yet is empty. */
    CHECK_EQ(mstore_list("test", MBOX_INBOX, NULL, list, 8, g_scratch, sizeof(g_scratch)), 0);

    put_msg(MBOX_INBOX, "10.eml", "Ann <ann@x.org>", "First", "Mon, 1 Dec 2026 09:00:00 +0000");
    put_msg(MBOX_INBOX, "12.eml", "bob@y.org",
            "=?UTF-8?Q?Caf=C3=A9?=", "Wed, 3 Dec 2026 09:00:00 +0000");
    put_msg(MBOX_INBOX, "11.eml", "Carol <c@z.org>", "Middle", "Tue, 2 Dec 2026 09:00:00 +0000");
    put_msg(MBOX_INBOX, "notes.txt", "x", "not mail", "Tue, 2 Dec 2026 09:00:00 +0000");

    mstore_state_t *st = calloc(1, sizeof(*st));
    mstore_set_unseen(st, 12, true);
    int n = mstore_list("test", MBOX_INBOX, st, list, 8, g_scratch, sizeof(g_scratch));
    CHECK_EQ(n, 3);
    STREQ(list[0].file, "12.eml");
    STREQ(list[0].from, "bob@y.org");
    STREQ(list[0].subject, "Caf\xc3\xa9");
    STREQ(list[0].to, "Me");
    CHECK(list[0].flags & MSTORE_UNSEEN);
    CHECK_EQ(list[0].num, 12);
    STREQ(list[1].subject, "Middle");
    STREQ(list[2].from, "Ann");
    CHECK(!(list[2].flags & MSTORE_UNSEEN));
    CHECK(fs_exists("/sd/PDA/.index/mail-test-Inbox.idx"));

    /* Again: from the index (same answer). */
    n = mstore_list("test", MBOX_INBOX, NULL, list, 8, g_scratch, sizeof(g_scratch));
    CHECK_EQ(n, 3);
    STREQ(list[0].subject, "Caf\xc3\xa9");
    CHECK(!(list[0].flags & MSTORE_UNSEEN)); /* no state given */

    /* A file changed, one removed, one added. */
    put_msg(MBOX_INBOX, "11.eml", "Carol <c@z.org>", "Middle (edited, longer)",
            "Tue, 2 Dec 2026 09:00:00 +0000");
    CHECK_EQ(mstore_remove("test", MBOX_INBOX, "10.eml"), 0);
    put_msg(MBOX_INBOX, "13.eml", "Dan <d@w.org>", "Newest", "Thu, 4 Dec 2026 09:00:00 +0000");
    n = mstore_list("test", MBOX_INBOX, NULL, list, 8, g_scratch, sizeof(g_scratch));
    CHECK_EQ(n, 3);
    STREQ(list[0].subject, "Newest");
    STREQ(list[2].subject, "Middle (edited, longer)");

    /* Too small a list keeps the newest. */
    n = mstore_list("test", MBOX_INBOX, NULL, list, 2, g_scratch, sizeof(g_scratch));
    CHECK_EQ(n, 2);
    STREQ(list[0].subject, "Newest");
    STREQ(list[1].subject, "Caf\xc3\xa9");
    free(st);
}

static void test_files(void)
{
    CHECK_EQ(mstore_next_num("test", MBOX_OUTBOX), 1);
    fs_writer_t w;
    CHECK_EQ(mstore_create("test", MBOX_OUTBOX, 1, &w), 0);
    fs_writer_puts(&w, "Subject: out\r\n\r\nbody\r\n");
    CHECK_EQ(fs_writer_commit(&w), 0);
    CHECK_EQ(mstore_next_num("test", MBOX_OUTBOX), 2);
    char buf[64];
    CHECK_EQ(mstore_read("test", MBOX_OUTBOX, "1.eml", buf, sizeof(buf)), 22);
    CHECK_EQ(mstore_read("test", MBOX_OUTBOX, "1.eml", buf, 8), 7); /* the start only */

    char nf[20];
    CHECK_EQ(mstore_move("test", MBOX_OUTBOX, "1.eml", MBOX_SENT, nf, sizeof(nf)), 0);
    STREQ(nf, "1.eml");
    CHECK(fs_exists("/sd/PDA/mail/test/Sent/1.eml"));
    CHECK(!fs_exists("/sd/PDA/mail/test/Outbox/1.eml"));
    CHECK_EQ(mstore_move("test", MBOX_INBOX, "13.eml", MBOX_TRASH, nf, sizeof(nf)), 0);
    CHECK_EQ(mstore_move("test", MBOX_INBOX, "12.eml", MBOX_TRASH, nf, sizeof(nf)), 0);
    STREQ(nf, "2.eml");
    CHECK_EQ(mstore_empty_trash("test", 0), 0); /* nothing that old */
    CHECK_EQ(mstore_empty_trash("test", 0xFFFFFFFFu), 2);
    CHECK_EQ(mstore_next_num("test", MBOX_TRASH), 1);

    CHECK_EQ(mstore_remove_account("test"), 0);
    CHECK(!fs_exists("/sd/PDA/mail/test"));
    CHECK(!fs_exists("/sd/PDA/.index/mail-test-Inbox.idx"));
}

static void test_state(void)
{
    mstore_state_t *st = calloc(1, sizeof(*st));
    mstore_set_unseen(st, 30, true);
    mstore_set_unseen(st, 10, true);
    mstore_set_unseen(st, 20, true);
    mstore_set_unseen(st, 20, true);
    CHECK_EQ(st->n_unseen, 3);
    CHECK(st->unseen[0] == 10 && st->unseen[1] == 20 && st->unseen[2] == 30);
    CHECK(mstore_is_unseen(st, 20) && !mstore_is_unseen(st, 25));

    CHECK(mstore_change(st, 20, MSTORE_OP_SEEN));
    CHECK(!mstore_is_unseen(st, 20));
    CHECK_EQ(st->n_pending, 1);
    CHECK(mstore_change(st, 20, MSTORE_OP_UNSEEN)); /* cancels */
    CHECK_EQ(st->n_pending, 0);
    CHECK(mstore_is_unseen(st, 20));
    CHECK(mstore_change(st, 10, MSTORE_OP_SEEN));
    CHECK(mstore_change(st, 10, MSTORE_OP_DELETE)); /* replaces */
    CHECK(mstore_change(st, 10, MSTORE_OP_SEEN));   /* already going: ignored */
    CHECK(mstore_change(st, 4000000000u, MSTORE_OP_DELETE));
    CHECK_EQ(st->n_pending, 2);
    CHECK(st->pending[0].uid == 10 && st->pending[0].op == MSTORE_OP_DELETE);
    st->uidvalidity = 3000000000u;

    CHECK_EQ(mstore_state_save("acct", st), 0);
    mstore_state_t *b = calloc(1, sizeof(*b));
    CHECK_EQ(mstore_state_load("acct", b, g_text, sizeof(g_text)), 0);
    CHECK_EQ(b->uidvalidity, 3000000000u);
    CHECK_EQ(b->n_unseen, 2);
    CHECK(b->unseen[0] == 20 && b->unseen[1] == 30);
    CHECK_EQ(b->n_pending, 2);
    CHECK(b->pending[1].uid == 4000000000u && b->pending[1].op == MSTORE_OP_DELETE);
    mstore_op_done(b, 10);
    CHECK_EQ(b->n_pending, 1);

    /* Missing and broken files give an empty state. */
    CHECK_EQ(mstore_state_load("none", b, g_text, sizeof(g_text)), 0);
    CHECK_EQ(b->n_unseen, 0);
    fs_write_file("/sd/PDA/mail/acct/Inbox/state.json", "{\"unseen\":[1,", 13);
    CHECK(mstore_state_load("acct", b, g_text, sizeof(g_text)) < 0);
    CHECK_EQ(b->n_unseen + b->n_pending + (int)b->uidvalidity, 0);

    /* A full unseen list forgets the oldest. */
    memset(st, 0, sizeof(*st));
    for (uint32_t u = 1; u <= MSTORE_UNSEEN_MAX + 5; u++)
        mstore_set_unseen(st, u, true);
    CHECK_EQ(st->n_unseen, MSTORE_UNSEEN_MAX);
    CHECK_EQ(st->unseen[0], 6);
    CHECK(mstore_is_unseen(st, MSTORE_UNSEEN_MAX + 5));
    free(st);
    free(b);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_paths();
    test_list();
    test_files();
    test_state();
    TEST_MAIN_END();
}
