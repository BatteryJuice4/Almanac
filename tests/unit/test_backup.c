/* test_backup.c — nightly backups (os/backup.h): when they are due, what is in them, none when
 * nothing changed, seven kept, parts put back with what was there saved first, and damaged or
 * foreign ZIP files. */
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/memo/memo_db.h"
#include "apps/todo/todo_db.h"
#include "os/backup.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/tz.h"
#include "os/templates.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

static char s_buf[65536];
static backup_item_t s_it[20];

static int64_t at(int y, int m, int d, int h)
{
    return (int64_t)dt_days_from_civil(y, m, d) * 86400 + h * 3600;
}

static void put(const char *path, const char *text)
{
    char dir[HAL_FS_PATH_MAX];
    snprintf(dir, sizeof(dir), "%.*s", (int)(strrchr(path, '/') - path), path);
    fs_mkdirs(dir);
    CHECK_EQ(fs_write_file(path, text, (int)strlen(text)), 0);
}

static bool holds(const char *path, const char *text)
{
    return fs_read_file(path, s_buf, sizeof(s_buf)) >= 0 && !strcmp(s_buf, text);
}

static void due(void)
{
    /* no time zone chosen: UTC */
    CHECK_EQ(backup_due_after(at(2026, 12, 13, 10)), at(2026, 12, 14, 3));
    CHECK_EQ(backup_due_after(at(2026, 12, 13, 2)), at(2026, 12, 13, 3));
    CHECK_EQ(backup_due_after(at(2026, 12, 13, 3)), at(2026, 12, 14, 3)); /* that one was it */
}

/* Changes `from` to `to` (the same length) everywhere in a file. */
static void patch(const char *path, const char *from, const char *to)
{
    int n = fs_read_file(path, s_buf, sizeof(s_buf)), k = (int)strlen(from), done = 0;
    for (int i = 0; i + k <= n; i++) {
        if (!memcmp(s_buf + i, from, (size_t)k)) {
            memcpy(s_buf + i, to, (size_t)k);
            done++;
        }
    }
    CHECK(done > 0);
    CHECK_EQ(fs_write_file(path, s_buf, n), 0);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    g_fake_rtc = at(2026, 12, 13, 10);
    due();

    unsigned parts;
    int memos;
    CHECK_EQ(backup_make(NULL), 1); /* a fresh device */
    CHECK_EQ(backup_list(s_it, 20), 0);

    cfg_set_str("sec.hash", "0123abcd");
    cfg_set_str("wifi.pass", "letmein");
    cfg_set_int("light.level", 40);
    cfg_set_bool("display.large_text", true);
    put(ADDR_FILE, "contacts, first\n");
    put(TODO_FILE, "[]\n");
    put(MEMO_DIR "/0001.md", "One\n");
    put(MEMO_DIR "/0002.md", "Two\n");
    fs_mkdirs(TPL_EVENTS);
    put(TPL_EVENTS "/Stand-up.json", "{}\n");
    CHECK_EQ(backup_make(NULL), 0);
    CHECK_EQ(backup_list(s_it, 20), 1);
    CHECK(!strcmp(s_it[0].name, "2026-12-13.zip"));
    CHECK_EQ(backup_look("2026-12-13.zip", &parts, &memos), 0);
    CHECK_EQ(parts, BACKUP_CONTACTS | BACKUP_TODOS | BACKUP_MEMOS | BACKUP_SETTINGS);
    CHECK_EQ(memos, 2);
    int n = fs_read_file(BACKUP_DIR "/2026-12-13.zip", s_buf, sizeof(s_buf));
    bool secret = false, large = false;
    for (int i = 0; i < n - 8; i++) {
        secret = secret || !memcmp(s_buf + i, "0123abcd", 8) || !memcmp(s_buf + i, "letmein", 7);
        large = large || !memcmp(s_buf + i, "large_te", 8);
    }
    CHECK(!secret); /* no passwords on the card */
    CHECK(large);
    CHECK(!fs_exists(BACKUP_DIR "/files.tmp"));
    CHECK(!fs_exists(BACKUP_DIR "/settings.tmp"));

    /* Nothing new, or only the light's level: no new one. A changed memo: one. */
    CHECK_EQ(backup_make(NULL), 1);
    cfg_set_int("light.level", 60);
    CHECK_EQ(backup_make(NULL), 1);
    put(MEMO_DIR "/0002.md", "Zwo\n"); /* the same length */
    CHECK_EQ(backup_make(NULL), 0);
    CHECK_EQ(backup_list(s_it, 20), 2);
    CHECK(!strcmp(s_it[0].name, "2026-12-13-2.zip"));

    /* Put the contacts and the memos of the first back: what was there is saved first, a memo
     * made since stays, the rest is left alone. */
    put(ADDR_FILE, "a bad sync\n");
    put(TODO_FILE, "[ ]\n");
    put(MEMO_DIR "/0003.md", "New since\n");
    CHECK_EQ(backup_restore("2026-12-13.zip", BACKUP_CONTACTS | BACKUP_MEMOS), 0);
    CHECK(holds(ADDR_FILE, "contacts, first\n"));
    CHECK(holds(MEMO_DIR "/0002.md", "Two\n"));
    CHECK(holds(MEMO_DIR "/0003.md", "New since\n"));
    CHECK(holds(TODO_FILE, "[ ]\n"));
    CHECK_EQ(backup_list(s_it, 20), 3);
    CHECK_EQ(backup_restore("2026-12-13-3.zip", BACKUP_CONTACTS), 0); /* and back again */
    CHECK(holds(ADDR_FILE, "a bad sync\n"));

    /* Settings: put back, but never the secret ones. */
    cfg_set_bool("display.large_text", false);
    cfg_set_str("sec.hash", "ffff");
    hal_fs_remove(TPL_EVENTS "/Stand-up.json");
    CHECK_EQ(backup_restore("2026-12-13.zip", BACKUP_SETTINGS), 0);
    CHECK(holds(TPL_EVENTS "/Stand-up.json", "{}\n"));
    CHECK(cfg_get_bool("display.large_text", false));
    CHECK(!strcmp(cfg_get_str("sec.hash", ""), "ffff"));
    CHECK(!strcmp(cfg_get_str("wifi.pass", ""), "letmein"));

    /* A damaged one changes nothing; names that lead elsewhere are not ours. */
    patch(BACKUP_DIR "/2026-12-13.zip", "contacts, first", "contacts, FIRST");
    CHECK(backup_restore("2026-12-13.zip", BACKUP_CONTACTS) < 0);
    CHECK(holds(ADDR_FILE, "a bad sync\n"));
    patch(BACKUP_DIR "/2026-12-13.zip", "memos/0001.md", "memos/../1.md");
    CHECK_EQ(backup_look("2026-12-13.zip", &parts, &memos), 0);
    CHECK_EQ(memos, 1);
    CHECK_EQ(backup_restore("2026-12-13.zip", BACKUP_MEMOS), 0);
    CHECK(!fs_exists("/sd/PDA/1.md"));
    put(BACKUP_DIR "/2026-12-12.zip", "not a ZIP file at all, only its name");
    CHECK(backup_look("2026-12-12.zip", &parts, &memos) < 0);
    CHECK(backup_look("../contacts.vcf", &parts, &memos) < 0);

    /* Seven stay; other files in the folder are left alone; the one being put back too. */
    put(BACKUP_DIR "/mine.zip", "x");
    for (int d = 14; d < 28; d++) {
        char t[32];
        g_fake_rtc = at(2026, 12, d, 3);
        snprintf(t, sizeof(t), "day %d\n", d);
        put(ADDR_FILE, t);
        CHECK_EQ(backup_make(NULL), 0);
    }
    CHECK_EQ(backup_list(s_it, 20), BACKUP_KEEP);
    CHECK(!strcmp(s_it[0].name, "2026-12-27.zip"));
    CHECK(!strcmp(s_it[6].name, "2026-12-21.zip"));
    CHECK(fs_exists(BACKUP_DIR "/mine.zip"));
    put(ADDR_FILE, "now\n");
    CHECK_EQ(backup_restore("2026-12-21.zip", BACKUP_CONTACTS), 0);
    CHECK(holds(ADDR_FILE, "day 21\n"));
    TEST_MAIN_END();
}
