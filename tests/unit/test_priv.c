/* test_priv.c — private records: SHA-256, the password store and modes (os/priv.h), and
 * the private mark in each file format (memo, vCard, iCalendar, to-do JSON). */
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/memo/memo_db.h"
#include "apps/todo/todo_db.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/priv.h"
#include "os/sha256.h"
#include "test.h"
#include "test_data.h"

static char s_buf[8192];

static const char *file(const char *path)
{
    int n = fs_read_file(path, s_buf, sizeof(s_buf));
    s_buf[n > 0 ? n : 0] = '\0';
    return s_buf;
}

static int count(const char *hay, const char *needle)
{
    int n = 0;
    for (const char *p = strstr(hay, needle); p; p = strstr(p + 1, needle)) {
        n++;
    }
    return n;
}

static void test_sha256(void)
{
    static const char *const abc =
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    uint8_t h[32];
    char hex[65];
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, "abc", 3);
    sha256_final(&s, h);
    for (int i = 0; i < 32; i++) {
        snprintf(hex + 2 * i, 3, "%02x", h[i]);
    }
    CHECK(!strcmp(hex, abc));
    /* Two blocks (56 bytes: the padding spills into a second block). */
    static const char *const two =
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1";
    const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256_init(&s);
    sha256_update(&s, m, strlen(m));
    sha256_final(&s, h);
    for (int i = 0; i < 32; i++) {
        snprintf(hex + 2 * i, 3, "%02x", h[i]);
    }
    CHECK(!strcmp(hex, two));
}

static void test_password(void)
{
    cfg_clear();
    CHECK(!priv_has_password());
    CHECK(priv_password_ok("anything"));
    CHECK_EQ(priv_mode(), PRIV_SHOW);
    priv_set_password("1234");
    CHECK(priv_has_password());
    CHECK(priv_password_ok("1234"));
    CHECK(!priv_password_ok("123"));
    CHECK(!priv_password_ok(""));
    /* Only a salted hash is kept. */
    CHECK(strstr(file(FS_SETTINGS), "1234") == NULL);
    CHECK_EQ((int)strlen(cfg_get_str("sec.hash", "")), 32);
    char h[33];
    priv_hash(cfg_get_str("sec.salt", ""), "1234", h);
    CHECK(!strcmp(h, cfg_get_str("sec.hash", "")));
    /* More private needs no password. */
    CHECK(priv_change_mode(PRIV_HIDE));
    CHECK_EQ(priv_mode(), PRIV_HIDE);
    CHECK(!priv_listed(true));
    CHECK(priv_listed(false));
    CHECK(!priv_findable(true));
    CHECK(priv_change_mode(PRIV_HIDE));
    cfg_set_int("sec.private", PRIV_MASK);
    CHECK(priv_listed(true));
    CHECK(priv_masked(true));
    CHECK(!priv_masked(false));
    CHECK(!priv_findable(true));
    /* Removing the password shows everything again. */
    priv_set_password("");
    CHECK(!priv_has_password());
    CHECK_EQ(priv_mode(), PRIV_SHOW);
    CHECK(priv_findable(true));
}

static void test_memo(void)
{
    size_t mark = os_app_heap_mark();
    CHECK(memo_db_init());
    fs_mkdirs(MEMO_DIR);
    const char *f = MEMO_PRIVATE_MARK "\r\n# Secret plans\nline two\n";
    CHECK_EQ(fs_write_file(MEMO_DIR "/0001.md", f, (int)strlen(f)), 0);
    const char *g = "Shopping\n";
    CHECK_EQ(fs_write_file(MEMO_DIR "/0002.md", g, (int)strlen(g)), 0);
    CHECK_EQ(memo_db_load(), 2);
    CHECK(memo_db_private(0));
    CHECK(!memo_db_private(1));
    CHECK(!strcmp(memo_db_title(0), "Secret plans"));
    char buf[256];
    CHECK(memo_db_read(0, buf, sizeof(buf)) > 0);
    CHECK(!strcmp(buf, "# Secret plans\nline two"));
    /* Saving keeps the mark; save_ex changes it. */
    CHECK_EQ(memo_db_save(0, "# Secret plans\nline 2"), 0);
    CHECK(!strcmp(file(MEMO_DIR "/0001.md"), MEMO_PRIVATE_MARK "\n# Secret plans\nline 2\n"));
    CHECK_EQ(memo_db_save_ex(0, "Not secret", false), 0);
    CHECK(!strcmp(file(MEMO_DIR "/0001.md"), "Not secret\n"));
    CHECK(!memo_db_private(0));
    CHECK_EQ(memo_db_save_ex(1, "Shopping", true), 1);
    CHECK_EQ(memo_db_load(), 2);
    CHECK(memo_db_private(1));
    /* The mark only counts alone on the first line. */
    const char *h = MEMO_PRIVATE_MARK " not alone\n";
    CHECK_EQ(fs_write_file(MEMO_DIR "/0003.md", h, (int)strlen(h)), 0);
    CHECK_EQ(memo_db_load(), 3);
    CHECK(!memo_db_private(2));
    os_app_heap_release(mark);
}

static void test_address(void)
{
    size_t mark = os_app_heap_mark();
    CHECK(addr_db_init());
    const char *f = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Ames;Kim;;;\r\nFN:Kim Ames\r\n"
                    "CLASS:CONFIDENTIAL\r\nEND:VCARD\r\n"
                    "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Bell;Ray;;;\r\nFN:Ray Bell\r\n"
                    "CLASS:PUBLIC\r\nEND:VCARD\r\n"
                    "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Cole;Sam;;;\r\nFN:Sam Cole\r\nEND:VCARD\r\n";
    CHECK_EQ(fs_write_file(ADDR_FILE, f, (int)strlen(f)), 0);
    CHECK_EQ(addr_db_load(), 3);
    CHECK(addr_db_private(0));
    CHECK(!addr_db_private(1));
    CHECK(!addr_db_private(2));
    /* Unchanged cards are copied as they were. */
    CHECK_EQ(addr_db_save(), 0);
    CHECK_EQ(count(file(ADDR_FILE), "CLASS:CONFIDENTIAL"), 1);
    /* Marking writes CLASS:PRIVATE once; unmarking drops CLASS. */
    addr_db_set_private(2, true);
    addr_db_set_private(1, true);
    addr_db_set_private(0, false);
    CHECK_EQ(addr_db_save(), 0);
    const char *out = file(ADDR_FILE);
    CHECK_EQ(count(out, "CLASS:PRIVATE"), 2);
    CHECK_EQ(count(out, "CLASS:"), 2);
    CHECK_EQ(addr_db_load(), 3);
    CHECK(!addr_db_private(0));
    CHECK(addr_db_private(1));
    CHECK(addr_db_private(2));
    os_app_heap_release(mark);
}

static void test_datebook(void)
{
    size_t mark = os_app_heap_mark();
    CHECK(dbk_db_init());
    const char *f = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//test//EN\r\n"
                    "BEGIN:VEVENT\r\nUID:a@x\r\nDTSTART;VALUE=DATE:20261120\r\n"
                    "SUMMARY:Doctor\r\nCLASS:PRIVATE\r\nEND:VEVENT\r\n"
                    "BEGIN:VEVENT\r\nUID:b@x\r\nDTSTART;VALUE=DATE:20261121\r\n"
                    "SUMMARY:Lunch\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    CHECK_EQ(fs_write_file(DBK_FILE, f, (int)strlen(f)), 0);
    CHECK_EQ(dbk_db_load(), 2);
    int doc = !strcmp(dbk_db_text(0, DBK_T_UID), "a@x") ? 0 : 1, lunch = 1 - doc;
    CHECK(dbk_db_get(doc)->flags & DBK_F_PRIVATE);
    CHECK(!(dbk_db_get(lunch)->flags & DBK_F_PRIVATE));
    CHECK_EQ(dbk_db_save(), 0);
    CHECK_EQ(count(file(DBK_FILE), "CLASS:PRIVATE"), 1);
    /* Swap: the doctor's visit public, lunch private (both rewritten from the flags). */
    dbk_db_get(doc)->flags = (uint8_t)((dbk_db_get(doc)->flags & ~DBK_F_PRIVATE) | DBK_F_DIRTY);
    dbk_db_get(lunch)->flags |= DBK_F_PRIVATE | DBK_F_DIRTY;
    CHECK_EQ(dbk_db_save(), 0);
    CHECK_EQ(count(file(DBK_FILE), "CLASS:"), 1);
    CHECK_EQ(dbk_db_load(), 2);
    doc = !strcmp(dbk_db_text(0, DBK_T_UID), "a@x") ? 0 : 1;
    lunch = 1 - doc;
    CHECK(!(dbk_db_get(doc)->flags & DBK_F_PRIVATE));
    CHECK(dbk_db_get(lunch)->flags & DBK_F_PRIVATE);
    /* A new event keeps the flag it was given. */
    dbk_event_t e = *dbk_db_get(lunch);
    e.day += 7;
    CHECK(dbk_db_add(&e, "Lunch again", "") >= 0);
    CHECK_EQ(dbk_db_save(), 0);
    CHECK_EQ(count(file(DBK_FILE), "CLASS:PRIVATE"), 2);
    os_app_heap_release(mark);
}

static void test_todo(void)
{
    size_t mark = os_app_heap_mark();
    CHECK(todo_db_init());
    todo_t t;
    const char *one = "{\"text\": \"Call the bank\", \"done\": false, \"priority\": 1, "
                      "\"private\": true}";
    CHECK(todo_db_parse(one, (int)strlen(one), &t));
    CHECK(t.priv);
    char out[256] = "";
    int n = todo_db_format(&t, out, sizeof(out) - 1);
    CHECK(n > 0 && strstr(out, "\"private\": true"));
    t.priv = false;
    memset(out, 0, sizeof(out));
    n = todo_db_format(&t, out, sizeof(out) - 1);
    CHECK(n > 0 && !strstr(out, "private"));
    const char *two = "{\"text\": \"x\", \"private\": false}";
    CHECK(todo_db_parse(two, (int)strlen(two), &t));
    CHECK(!t.priv);
    os_app_heap_release(mark);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs(FS_DATA_DIR);
    test_sha256();
    test_password();
    test_memo();
    test_address();
    test_datebook();
    test_todo();
    TEST_MAIN_END();
}
