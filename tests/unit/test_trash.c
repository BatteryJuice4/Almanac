/* test_trash.c — deleted records in PDA/trash/ (apps/trash/trash.h): names, every kind out and
 * back exactly as it was, private marks, and what is older than 30 days going by itself. */
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/memo/memo_db.h"
#include "apps/sketch/sketch_db.h"
#include "apps/todo/todo_db.h"
#include "apps/trash/trash.h"
#include "os/dt.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

#define CHECK_STR(a, b)                                                                            \
    do {                                                                                           \
        const char *a_ = (a), *b_ = (b);                                                           \
        if (strcmp(a_, b_) != 0) {                                                                 \
            fprintf(stderr, "got: %s\nnot: %s\n", a_, b_);                                         \
        }                                                                                          \
        CHECK(!strcmp(a_, b_));                                                                    \
    } while (0)

static trash_item_t s_it[64];
static char s_buf[8192];

static int64_t at(int y, int m, int d, int h)
{
    return (int64_t)dt_days_from_civil(y, m, d) * 86400 + h * 3600;
}

static const char *title(int i)
{
    static char t[64];
    trash_title(&s_it[i], t, sizeof(t));
    return t;
}

static void write(const char *path, const char *text)
{
    char dir[HAL_FS_PATH_MAX];
    snprintf(dir, sizeof(dir), "%.*s", (int)(strrchr(path, '/') - path), path);
    fs_mkdirs(dir);
    CHECK_EQ(fs_write_file(path, text, (int)strlen(text)), 0);
}

static void names(void)
{
    trash_item_t it;
    CHECK(trash_parse_name("20261213T101500-memo-0003.md", &it));
    CHECK_EQ(it.kind, TRASH_MEMO);
    CHECK(!it.priv);
    CHECK_EQ(it.when, at(2026, 12, 13, 10) + 15 * 60);
    CHECK(trash_parse_name("20261213T101500-private-contact.vcf", &it));
    CHECK_EQ(it.kind, TRASH_CONTACT);
    CHECK(it.priv);
    CHECK(trash_parse_name("20261213T101500-photo-private-party.jpg", &it));
    CHECK(!it.priv); /* only its own name */
    CHECK(!trash_parse_name("20261313T101500-memo-0003.md", &it));
    CHECK(!trash_parse_name("20260231T101500-memo-0003.md", &it));
    CHECK(!trash_parse_name("20261213T101500-memory.md", &it));
    CHECK(!trash_parse_name("20261213T101500-", &it));
    CHECK(!trash_parse_name("notes.txt", &it));
    CHECK(!trash_parse_name("", &it));
}

static void files(void)
{
    CHECK(memo_db_init());
    write(MEMO_DIR "/0001.md", "# Grocery list\nMilk\n");
    write(MEMO_DIR "/0002.md", MEMO_PRIVATE_MARK "\n\nDiary\n");
    CHECK_EQ(memo_db_load() >= 0, 1);
    for (int i = memo_db_count() - 1; i >= 0; i--) {
        CHECK(trash_memo(i));
        CHECK_EQ(memo_db_delete(i), 0); /* its file has gone: not an error */
    }
    CHECK_EQ(memo_db_load(), 0);
    int n = trash_scan(s_it, 64);
    CHECK_EQ(n, 2);
    bool diary = false;
    for (int i = 0; i < n; i++) {
        if (s_it[i].priv) {
            diary = true;
            CHECK_STR(title(i), "Diary");
        }
    }
    CHECK(diary);
    write(MEMO_DIR "/0001.md", "A new one\n"); /* the name is taken by now */
    for (int i = 0; i < n; i++) {
        CHECK_EQ(trash_put_back(&s_it[i]), 0);
    }
    CHECK_EQ(trash_scan(s_it, 64), 0);
    CHECK(fs_read_file(MEMO_DIR "/0001.md", s_buf, sizeof(s_buf)) > 0);
    CHECK_STR(s_buf, "A new one\n");
    CHECK(fs_read_file(MEMO_DIR "/0001-2.md", s_buf, sizeof(s_buf)) > 0);
    CHECK_STR(s_buf, "# Grocery list\nMilk\n");
    CHECK(fs_read_file(MEMO_DIR "/0002.md", s_buf, sizeof(s_buf)) > 0);
    CHECK_STR(s_buf, MEMO_PRIVATE_MARK "\n\nDiary\n");

    write("/sd/PDA/voice/Band practice.wav", "RIFF");
    CHECK(trash_file(TRASH_VOICE, "/sd/PDA/voice/Band practice.wav", false));
    CHECK(!fs_exists("/sd/PDA/voice/Band practice.wav"));
    CHECK(!trash_file(TRASH_VOICE, "/sd/PDA/voice/None.wav", false));
    write("/sd/PDA/photos/private-A long name that a computer gave to it, 2026.jpg", "JPEG");
    CHECK(trash_file(TRASH_PHOTO, "/sd/PDA/photos/private-A long name that a computer gave to it, 2026.jpg",
                     false));
    g_fake_rtc += 60;
    CHECK_EQ(trash_scan(s_it, 64), 2);
    int ph = s_it[0].kind == TRASH_PHOTO ? 0 : 1;
    CHECK(!strncmp(title(ph), "private-A long name that a", 26));
    CHECK_EQ(trash_put_back(&s_it[ph]), 0); /* its name's start, and .jpg */
    CHECK_EQ(trash_scan(s_it, 64), 1);
    CHECK_STR(title(0), "Band practice");
    CHECK_EQ(trash_put_back(&s_it[0]), 0);
    CHECK(fs_exists("/sd/PDA/voice/Band practice.wav"));
    CHECK_EQ(trash_scan(s_it, 64), 0);
}

static void contacts(void)
{
    static const char card[] = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Okafor;Ada;;;\r\nFN:Ada Okafor\r\n"
                               "TEL;TYPE=WORK:555 0100\r\nX-PET:Cat\\, black\r\nUID:ada-1\r\n"
                               "CLASS:PRIVATE\r\nEND:VCARD\r\n";
    static const char other[] = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Berg;Bo;;;\r\nFN:Bo Berg\r\n"
                                "UID:bo-1\r\nEND:VCARD\r\n";
    char both[600];
    snprintf(both, sizeof(both), "%s%s", card, other);
    write(ADDR_FILE, both);
    size_t mark = os_app_heap_mark();
    CHECK(addr_db_init());
    CHECK(addr_db_load() >= 0);
    CHECK_EQ(addr_db_count(), 2);
    CHECK(trash_contact(0));
    addr_db_remove(0);
    CHECK_EQ(addr_db_save(), 0);
    addr_db_close();
    os_app_heap_release(mark);
    CHECK(fs_read_file(ADDR_FILE, s_buf, sizeof(s_buf)) > 0);
    CHECK_STR(s_buf, other);
    CHECK_EQ(trash_scan(s_it, 64), 1);
    CHECK(s_it[0].priv);
    CHECK_STR(title(0), "Ada Okafor");
    CHECK_EQ(trash_put_back(&s_it[0]), 0);
    CHECK_EQ(trash_scan(s_it, 64), 0);
    CHECK(fs_read_file(ADDR_FILE, s_buf, sizeof(s_buf)) > 0);
    snprintf(both, sizeof(both), "%s%s", other, card);
    CHECK_STR(s_buf, both); /* byte for byte: the pet, the UID, the private mark */
}

static void events(void)
{
    write(DBK_FILE, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//T//EN\r\n"
                    "BEGIN:VEVENT\r\nUID:choir-1\r\nDTSTART:20261215T190000\r\n"
                    "DTEND:20261215T200000\r\nRRULE:FREQ=WEEKLY\r\nSUMMARY:Choir\\, all\r\n"
                    "X-ROOM:2\r\nEND:VEVENT\r\n"
                    "BEGIN:VEVENT\r\nUID:choir-1\r\nRECURRENCE-ID:20261222T190000\r\n"
                    "DTSTART:20261223T190000\r\nDTEND:20261223T200000\r\nSUMMARY:Choir moved\r\n"
                    "END:VEVENT\r\nEND:VCALENDAR\r\n");
    size_t mark = os_app_heap_mark();
    CHECK(dbk_db_init());
    CHECK(dbk_db_load() >= 0);
    CHECK(trash_event(0));
    dbk_db_remove(0);
    CHECK_EQ(dbk_db_save(), 0);
    dbk_db_close();
    os_app_heap_release(mark);
    CHECK(fs_read_file(DBK_FILE, s_buf, sizeof(s_buf)) > 0);
    CHECK(!strstr(s_buf, "SUMMARY:Choir\\, all"));
    CHECK_EQ(trash_scan(s_it, 64), 1);
    CHECK(strstr(title(0), ": Choir, all") != NULL);
    CHECK_EQ(trash_put_back(&s_it[0]), 0);
    CHECK(fs_read_file(DBK_FILE, s_buf, sizeof(s_buf)) > 0);
    CHECK(strstr(s_buf, "UID:choir-1\r\nDTSTART:20261215T190000") != NULL);
    CHECK(strstr(s_buf, "X-ROOM:2") != NULL);
    CHECK(strstr(s_buf, "RRULE:FREQ=WEEKLY") != NULL);
    CHECK(strstr(s_buf, "RECURRENCE-ID:20261222T190000") != NULL); /* the moved date too */
}

static void todos(void)
{
    write(TODO_FILE, "[{\"id\": \"a\", \"text\": \"One \\\"q\\\"\", \"done\": true, \"priority\": 1},\n"
                     "{\"id\": \"b\", \"text\": \"Two\", \"done\": false, \"priority\": 2},\n"
                     "{\"id\": \"c\", \"text\": \"Three\", \"done\": true, \"priority\": 3, "
                     "\"due\": \"2026-12-24\"},\n"
                     "{\"id\": \"d\", \"text\": \"Bank\", \"done\": true, \"priority\": 4, "
                     "\"private\": true}]\n");
    size_t mark = os_app_heap_mark();
    CHECK(todo_db_init());
    CHECK_EQ(todo_db_load() >= 0, 1);
    CHECK_EQ(todo_db_count(), 4);
    CHECK(trash_todos_done());
    CHECK_EQ(todo_db_purge_done(), 3);
    CHECK_EQ(todo_db_save(), 0);
    os_app_heap_release(mark);
    CHECK_EQ(trash_scan(s_it, 64), 2); /* the private one apart */
    int open = s_it[0].priv ? 1 : 0;
    CHECK(s_it[1 - open].priv);
    CHECK_STR(title(1 - open), "Bank");
    CHECK_STR(title(open), "2 items: One \"q\"");
    CHECK_EQ(trash_put_back(&s_it[0]), 0);
    CHECK_EQ(trash_put_back(&s_it[1]), 0);
    mark = os_app_heap_mark();
    CHECK(todo_db_init());
    CHECK(todo_db_load() >= 0);
    CHECK_EQ(todo_db_count(), 4);
    int seen = 0;
    for (int i = 0; i < todo_db_count(); i++) {
        const todo_t *t = todo_db_get(i);
        if (!strcmp(t->id, "c")) {
            seen++;
            CHECK(t->done);
            CHECK_EQ(t->due, dt_days_from_civil(2026, 12, 24));
        } else if (!strcmp(t->id, "d")) {
            seen++;
            CHECK(t->priv);
        }
    }
    CHECK_EQ(seen, 2); /* with their own IDs */
    os_app_heap_release(mark);
}

static void old_ones(void)
{
    char p[HAL_FS_PATH_MAX];
    g_fake_rtc = at(2026, 12, 31, 12);
    for (int i = 0; i < 20; i++) { /* more than one round */
        snprintf(p, sizeof(p), TRASH_DIR "/20261130T1000%02d-memo-%04d.md", i, i);
        write(p, "Old\n");
    }
    write(TRASH_DIR "/20261201T130000-memo-0100.md", "Kept, just\n");
    write(TRASH_DIR "/19700101T000500-memo-0101.md", "No clock then\n");
    write(TRASH_DIR "/notes.txt", "not ours\n");
    CHECK_EQ(trash_scan(s_it, 64), 2);
    CHECK_STR(title(0), "No clock then"); /* its 30 days start now */
    CHECK_EQ(s_it[0].when, g_fake_rtc);
    CHECK_STR(title(1), "Kept, just");
    CHECK(fs_exists(TRASH_DIR "/notes.txt"));
    g_fake_rtc = 0; /* a lost clock deletes nothing */
    CHECK_EQ(trash_scan(s_it, 64), 2);
    g_fake_rtc = at(2027, 1, 31, 13);
    CHECK_EQ(trash_scan(s_it, 64), 0);
    CHECK_EQ(hal_fs_remove(TRASH_DIR "/notes.txt"), 0);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    g_fake_rtc = at(2026, 12, 13, 10);
    names();
    files();
    contacts();
    events();
    todos();
    old_ones();
    TEST_MAIN_END();
}
