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

static int32_t day(int y, int m, int d)
{
    return dt_days_from_civil(y, m, d);
}

/* Ticks an item with this rule and date off on `today`; its next date (TODO_NO_DUE: done). */
static int32_t next(const char *rule, int32_t due, int32_t today)
{
    while (todo_db_count()) {
        todo_db_remove(0);
    }
    todo_t t = item("again", 1, due);
    snprintf(t.repeat, sizeof(t.repeat), "%s", rule);
    int i = todo_db_tick(todo_db_add(&t), today);
    return todo_db_get(i)->done ? TODO_NO_DUE : todo_db_get(i)->due;
}

static void rules(int unit, int n, int32_t due, const char *rule, const char *text)
{
    char got[TODO_REP_MAX];
    int u, k;
    todo_rep_make(unit, n, due, got, sizeof(got));
    CHECK(!strcmp(got, rule));
    CHECK(todo_rep_read(got, &u, &k));
    CHECK_EQ(u, unit);
    CHECK_EQ(k, n);
    todo_rep_text(got, got, sizeof(got));
    CHECK(!strcmp(got, text));
}

/* Sub-items: "parent" kept through a save, ticked with their item, unticked when it repeats,
 * set free when their item is deleted as done. */
static void sub_items(void)
{
    while (todo_db_count()) {
        todo_db_remove(0);
    }
    todo_t p = item("Trip", 1, TODO_NO_DUE);
    int pi = todo_db_add(&p);
    char pid[RECID_MAX];
    strcpy(pid, todo_db_get(pi)->id);
    for (int k = 0; k < 2; k++) {
        todo_t c = item(k ? "Charger" : "Passport", 2, TODO_NO_DUE);
        strcpy(c.parent, pid);
        todo_db_add(&c);
    }
    CHECK_EQ(todo_db_save(), 0);
    CHECK_EQ(todo_db_load(), 3);
    pi = todo_db_find(pid);
    CHECK(pi >= 0);
    int done = -1;
    CHECK_EQ(todo_db_children(pi, &done), 2);
    CHECK_EQ(done, 0);
    char line[TODO_LINE_MAX];
    CHECK(todo_db_format(todo_db_get(1), line, sizeof(line)) > 0);
    CHECK(strstr(line, "\"parent\": \"") != NULL);
    todo_t back;
    CHECK(todo_db_parse(line, (int)strlen(line), &back));
    CHECK(!strcmp(back.parent, pid));

    todo_db_tick(pi, day(2026, 12, 13)); /* no rule: its sub-items done too */
    CHECK_EQ(todo_db_children(pi, &done), 2);
    CHECK_EQ(done, 2);

    todo_db_get(pi)->done = false; /* a weekly one now: ticking unticks its steps */
    todo_db_get(pi)->due = day(2026, 12, 13);
    strcpy(todo_db_get(pi)->repeat, "FREQ=WEEKLY");
    todo_db_tick(pi, day(2026, 12, 13));
    pi = todo_db_find(pid);
    CHECK_EQ(todo_db_children(pi, &done), 2);
    CHECK_EQ(done, 0);
    CHECK_EQ(todo_db_get(pi)->due, day(2026, 12, 20));

    todo_db_get(pi)->done = true; /* deleted as done: the steps are items of their own */
    todo_db_get(pi)->repeat[0] = '\0';
    CHECK_EQ(todo_db_purge_done(), 2); /* it and the copy its last tick left */
    CHECK_EQ(todo_db_count(), 2);
    for (int i = 0; i < todo_db_count(); i++) {
        CHECK(todo_db_get(i)->parent[0] == '\0');
    }
}

static void repeating(void)
{
    rules(TODO_REP_NONE, 1, 0, "", "Never");
    rules(TODO_REP_DAY, 3, day(2026, 12, 13), "FREQ=DAILY;INTERVAL=3", "Every 3 days");
    rules(TODO_REP_WEEK, 1, day(2026, 12, 31), "FREQ=WEEKLY", "Every week");
    rules(TODO_REP_MONTH, 1, day(2026, 12, 28), "FREQ=MONTHLY", "Every month");
    rules(TODO_REP_MONTH, 2, day(2026, 12, 31),
          "FREQ=MONTHLY;INTERVAL=2;BYMONTHDAY=28,29,30,31;BYSETPOS=-1", "Every 2 months");
    rules(TODO_REP_YEAR, 1, day(2028, 2, 29),
          "FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=28,29;BYSETPOS=-1", "Every year");
    int u, n;
    CHECK(!todo_rep_read("FREQ=MONTHLY;BYDAY=1MO", &u, &n));
    CHECK(!todo_rep_read("nonsense", &u, &n));

    /* On time, early, late. */
    int32_t sun = day(2026, 12, 13);
    CHECK_EQ(next("FREQ=DAILY", sun, sun), sun + 1);
    CHECK_EQ(next("FREQ=DAILY", sun - 1, sun), sun); /* yesterday's: today's is still to do */
    CHECK_EQ(next("FREQ=DAILY;INTERVAL=3", sun - 2, sun), sun + 3); /* from the day it was done */
    CHECK_EQ(next("FREQ=WEEKLY", sun, sun - 2), sun + 7);
    CHECK_EQ(next("FREQ=WEEKLY", sun - 10, sun), sun + 4); /* keeps its Thursday */
    CHECK_EQ(next("FREQ=WEEKLY;INTERVAL=2", sun, sun), sun + 14);
    /* The 31st: the last day of shorter months, and the 31st again after them. */
    const char *last = "FREQ=MONTHLY;BYMONTHDAY=28,29,30,31;BYSETPOS=-1";
    CHECK_EQ(next(last, day(2027, 1, 31), day(2027, 1, 31)), day(2027, 2, 28));
    CHECK_EQ(next(last, day(2027, 2, 28), day(2027, 2, 28)), day(2027, 3, 31));
    CHECK_EQ(next("FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=28,29;BYSETPOS=-1", day(2028, 2, 29), day(2028, 2, 29)),
             day(2029, 2, 28));
    CHECK_EQ(next("FREQ=MONTHLY;BYDAY=1MO", day(2026, 12, 7), sun), day(2027, 1, 4));
    /* Rules with an end, and one nobody can read: then it is simply done. */
    CHECK_EQ(next("FREQ=DAILY;UNTIL=20261214", sun, sun), sun + 1);
    CHECK_EQ(next("FREQ=DAILY;UNTIL=20261213T235959Z", sun, sun), TODO_NO_DUE);
    CHECK_EQ(next("FREQ=WEEKLY;COUNT=1", sun, sun), TODO_NO_DUE);
    CHECK_EQ(next("SOMETIMES", sun, sun), TODO_NO_DUE);
    CHECK_EQ(next("FREQ=WEEKLY;COUNT=5;INTERVAL=1", sun, sun), sun + 7);
    CHECK(!strcmp(todo_db_get(0)->repeat, "") && !strcmp(todo_db_get(1)->repeat, "FREQ=WEEKLY;COUNT=4;INTERVAL=1"));

    /* What is left: a done copy with its own ID and no rule; the item keeps its ID. */
    CHECK_EQ(next("FREQ=WEEKLY", sun, sun), sun + 7);
    CHECK_EQ(todo_db_count(), 2);
    char id[RECID_MAX];
    strcpy(id, todo_db_get(1)->id);
    CHECK(todo_db_get(0)->done && todo_db_get(0)->due == sun && !todo_db_get(0)->repeat[0]);
    CHECK(strcmp(id, todo_db_get(0)->id) != 0);
    /* Taken back: as before. Only once, and only the last one. */
    CHECK_EQ(todo_db_untick(1), -1);
    CHECK_EQ(todo_db_untick(0), 0);
    CHECK_EQ(todo_db_count(), 1);
    CHECK(!todo_db_get(0)->done && todo_db_get(0)->due == sun && !strcmp(todo_db_get(0)->id, id));
    CHECK(!strcmp(todo_db_get(0)->repeat, "FREQ=WEEKLY"));
    CHECK_EQ(todo_db_untick(0), -1);

    /* Saved and loaded; ticked by a program that does not know repeats. */
    CHECK_EQ(todo_db_save(), 0);
    CHECK_EQ(todo_db_load(), 1);
    CHECK(!strcmp(todo_db_get(0)->repeat, "FREQ=WEEKLY"));
    todo_db_get(0)->done = true;
    todo_t b = item("plain", 1, sun);
    b.done = true;
    todo_db_add(&b);
    CHECK_EQ(todo_db_roll(sun), 1);
    CHECK_EQ(todo_db_count(), 3);
    CHECK_EQ(todo_db_roll(sun), 0);
    CHECK(!todo_db_get(2)->done && todo_db_get(2)->due == sun + 7);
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

    /* The person it is with. */
    char with[400];
    back = t;
    CHECK(people_add(back.who, sizeof(back.who), "ada-1", "Ada \"O\""));
    n = todo_db_format(&back, with, sizeof(with));
    CHECK(n > 0 && strstr(with, "\"contact\": {\"id\": \"ada-1\", \"name\": \"Ada \\\"O\\\"\"}"));
    todo_t third;
    CHECK(todo_db_parse(with, n, &third) && !strcmp(third.who, back.who));
    const char *odd = "{\"text\": \"a\", \"contact\": {\"x\": [1], \"name\": \"Bo\"}}";
    CHECK(todo_db_parse(odd, (int)strlen(odd), &third) && !strcmp(third.who, "\tBo\n"));
    odd = "{\"text\": \"a\", \"contact\": \"Bo\"}";
    CHECK(todo_db_parse(odd, (int)strlen(odd), &third) && !third.who[0]);

    repeating();
    sub_items();
    TEST_MAIN_END();
}
