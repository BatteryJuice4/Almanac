/* test_todo.c — To Do storage: sorting, save/load round trip, damaged files. */
#include <string.h>

#include "apps/todo/todo_db.h"
#include "os/dt.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

static todo_t item(const char *text, int prio, int32_t due)
{
    todo_t t;
    memset(&t, 0, sizeof(t));
    strcpy(t.text, text);
    t.priority = (uint8_t)prio;
    t.due = due;
    return t;
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    CHECK(todo_db_init());
    int32_t d1 = dt_days_from_civil(2026, 11, 20);

    CHECK_EQ(todo_db_load(), 0); /* no file yet */
    CHECK(todo_db_writable());

    /* Sorted by priority, then due date (undated last), else insertion order. */
    todo_t a = item("b-undated", 2, TODO_NO_DUE);
    todo_db_add(&a);
    a = item("a-p1", 1, TODO_NO_DUE);
    todo_db_add(&a);
    a = item("c-dated", 2, d1);
    todo_db_add(&a);
    a = item("d-undated-2", 2, TODO_NO_DUE);
    todo_db_add(&a);
    CHECK(!strcmp(todo_db_get(0)->text, "a-p1"));
    CHECK(!strcmp(todo_db_get(1)->text, "c-dated"));
    CHECK(!strcmp(todo_db_get(2)->text, "b-undated"));
    CHECK(!strcmp(todo_db_get(3)->text, "d-undated-2"));

    /* Edit + resort. */
    todo_db_get(3)->priority = 1;
    CHECK_EQ(todo_db_resort(3), 1);

    /* Save, reload: same list; quotes survive. */
    strcpy(todo_db_get(0)->text, "say \"hi\"");
    todo_db_get(0)->done = true;
    CHECK_EQ(todo_db_save(), 0);
    CHECK_EQ(todo_db_load(), 4);
    CHECK(!strcmp(todo_db_get(0)->text, "say \"hi\""));
    CHECK(todo_db_get(0)->done);
    CHECK_EQ(todo_db_get(2)->due, d1);

    CHECK_EQ(todo_db_purge_done(), 1);
    CHECK_EQ(todo_db_count(), 3);

    /* IDs: every item has one, kept across saves; no change times while the clock is
     * unset. */
    char id0[RECID_MAX], id1[RECID_MAX];
    strcpy(id0, todo_db_get(0)->id);
    strcpy(id1, todo_db_get(1)->id);
    CHECK_EQ(strlen(id0), RECID_LEN);
    CHECK(strcmp(id0, id1) != 0);
    CHECK_EQ(todo_db_save(), 0);
    CHECK_EQ(todo_db_load(), 3);
    CHECK(!strcmp(todo_db_get(0)->id, id0));
    CHECK(!strcmp(todo_db_get(1)->id, id1));
    CHECK_EQ(todo_db_get(0)->changed, 0);
    /* With the clock set, only the item that changed gets a change time. */
    g_fake_rtc = 1795534200; /* 2026-11-24 15:30:00 UTC */
    todo_db_get(1)->done = true;
    CHECK_EQ(todo_db_save(), 0);
    char file[1024];
    int fl = fs_read_file(TODO_FILE, file, sizeof(file) - 1);
    CHECK(fl > 0);
    file[fl > 0 ? fl : 0] = '\0';
    const char *ch = strstr(file, "\"changed\": \"2026-11-24T15:30:00Z\"");
    CHECK(ch != NULL);
    CHECK(ch && strstr(ch + 1, "\"changed\"") == NULL); /* only that one item */
    CHECK_EQ(todo_db_load(), 3);
    CHECK_EQ(todo_db_get(0)->changed, 0);
    CHECK_EQ(todo_db_get(1)->changed, 1795534200);
    CHECK(!strcmp(todo_db_get(1)->id, id1));
    /* Saving again without changes keeps that time. */
    g_fake_rtc = 1795534200 + 3600;
    CHECK_EQ(todo_db_save(), 0);
    CHECK_EQ(todo_db_load(), 3);
    CHECK_EQ(todo_db_get(1)->changed, 1795534200);
    g_fake_rtc = 0;
    /* A received item with an ID already in the list gets a new one. */
    todo_t dup = *todo_db_get(0);
    int at = todo_db_add(&dup);
    CHECK(at >= 0 && strcmp(todo_db_get(at)->id, id0) != 0);
    CHECK_EQ(strlen(todo_db_get(at)->id), RECID_LEN);
    todo_db_remove(at);

    /* A hand-written file: unknown keys ignored, priority clamped, bad dates dropped,
     * unsorted input sorted. */
    const char *pc = "[{\"text\":\"low\",\"priority\":9,\"note\":{\"x\":[1]}},"
                     "{\"text\":\"high\",\"priority\":0,\"due\":\"2026-02-30\","
                     "\"id\":\"pc-1\",\"changed\":\"2026-01-02T03:04:05Z\"}]";
    CHECK_EQ(fs_write_file(TODO_FILE, pc, (int)strlen(pc)), 0);
    CHECK_EQ(todo_db_load(), 2);
    CHECK(todo_db_writable());
    /* A computer's ID and time are kept as they are; the item without one gets one. */
    CHECK(!strcmp(todo_db_get(0)->id, "pc-1"));
    CHECK_EQ(todo_db_get(0)->changed, recid_parse_time("20260102T030405Z"));
    CHECK_EQ(strlen(todo_db_get(1)->id), RECID_LEN);
    CHECK(!strcmp(todo_db_get(0)->text, "high"));
    CHECK_EQ(todo_db_get(0)->priority, 1);
    CHECK_EQ(todo_db_get(0)->due, TODO_NO_DUE);
    CHECK_EQ(todo_db_get(1)->priority, 5);

    /* A damaged file is shown read-only and never overwritten. */
    const char *bad = "[{\"text\":\"ok\"}, {\"text\": oops}]";
    CHECK_EQ(fs_write_file(TODO_FILE, bad, (int)strlen(bad)), 0);
    CHECK_EQ(todo_db_load(), 1);
    CHECK(!todo_db_writable());
    CHECK(todo_db_save() < 0);
    char buf[128];
    CHECK_EQ(fs_read_file(TODO_FILE, buf, sizeof(buf)), (int)strlen(bad));

    /* An empty file is an empty list. */
    CHECK_EQ(fs_write_file(TODO_FILE, "", 0), 0);
    CHECK_EQ(todo_db_load(), 0);
    CHECK(todo_db_writable());

    /* Beaming: one item as a JSON object, and back. */
    todo_t t = {.priority = 2, .due = dt_days_from_civil(2026, 12, 1), .changed = 1795534200};
    snprintf(t.text, sizeof(t.text), "Ask \"Sam\" about the case");
    snprintf(t.id, sizeof(t.id), "b9e2");
    char one[256];
    int n = todo_db_format(&t, one, sizeof(one));
    CHECK(n > 0);
    one[n] = '\0';
    CHECK(!strcmp(one, "{\"id\": \"b9e2\", \"text\": \"Ask \\\"Sam\\\" about the case\", "
                       "\"done\": false, \"priority\": 2, \"due\": \"2026-12-01\", "
                       "\"changed\": \"2026-11-24T15:30:00Z\"}\n"));
    CHECK_EQ(todo_db_format(&t, one, 10), -1);
    todo_t back;
    CHECK(todo_db_parse(one, n, &back));
    CHECK(!strcmp(back.text, t.text));
    CHECK_EQ(back.priority, 2);
    CHECK_EQ(back.due, t.due);
    CHECK(!back.done);
    CHECK(!strcmp(back.id, "b9e2"));
    CHECK_EQ(back.changed, 1795534200);
    CHECK(!todo_db_parse("[1]", 3, &back));
    CHECK(!todo_db_parse("{\"text\": \"a\"} junk", 16, &back));
    CHECK(!todo_db_parse("{\"text\": \"\"}", 12, &back)); /* no text */

    TEST_MAIN_END();
}
