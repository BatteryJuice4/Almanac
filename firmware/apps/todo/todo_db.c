#include "apps/todo/todo_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/datebook/dbk_rule.h"
#include "hal.h"
#include "os/crc32.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/tr.h"
#include "os/os.h"

#define TAG "todo"

/* Per item: the text (escaped), the ID, the rule, the person, and ~155 bytes of keys and values. */
#define FILE_MAX (TODO_MAX * (TODO_TEXT_MAX + RECID_MAX + TODO_REP_MAX + PERSON_TEXT + 168) + 64)

static todo_t *s_items; /* TODO_MAX items on the app heap */
static int s_count;
static bool s_writable = true;
static struct { /* the last tick of a repeating item, to take back */
    char copy[RECID_MAX], item[RECID_MAX], repeat[TODO_REP_MAX];
    int32_t due;
} s_tick;

bool todo_db_init(void)
{
    s_tick.copy[0] = '\0';
    s_count = 0;
    s_items = os_app_alloc_raw(TODO_MAX * sizeof(todo_t));
    return s_items != NULL;
}

int todo_db_count(void)
{
    return s_count;
}

bool todo_db_writable(void)
{
    return s_writable;
}

todo_t *todo_db_get(int i)
{
    return (i >= 0 && i < s_count) ? &s_items[i] : NULL;
}

/* Sort key order: priority, then due date (none last). */
static int cmp(const todo_t *a, const todo_t *b)
{
    if (a->priority != b->priority) {
        return a->priority - b->priority;
    }
    if (a->due != b->due) {
        if (a->due == TODO_NO_DUE) {
            return 1;
        }
        if (b->due == TODO_NO_DUE) {
            return -1;
        }
        return a->due < b->due ? -1 : 1;
    }
    return 0;
}

/* Moves item i left or right until the list is sorted again (stable). */
int todo_db_resort(int i)
{
    if (i < 0 || i >= s_count) {
        return i;
    }
    todo_t t = s_items[i];
    while (i > 0 && cmp(&s_items[i - 1], &t) > 0) {
        s_items[i] = s_items[i - 1];
        i--;
    }
    while (i < s_count - 1 && cmp(&s_items[i + 1], &t) < 0) {
        s_items[i] = s_items[i + 1];
        i++;
    }
    s_items[i] = t;
    return i;
}

/* Index of the item with this ID, or -1. */
static int find_id(const char *id)
{
    for (int i = 0; id[0] && i < s_count; i++) {
        if (!strcmp(s_items[i].id, id)) {
            return i;
        }
    }
    return -1;
}

/* Checksum of what the user sees and edits (not the ID or the change time). */
static uint32_t content_sum(const todo_t *t)
{
    uint8_t flags[3] = {t->done, t->priority, t->priv};
    uint32_t c = crc32_update(0, t->text, (int)strlen(t->text));
    c = crc32_update(c, flags, sizeof(flags));
    c = crc32_update(c, &t->due, sizeof(t->due));
    c = crc32_update(c, t->repeat, (int)strlen(t->repeat));
    c = crc32_update(c, t->who, (int)strlen(t->who));
    return c ? c : 1; /* 0 means "new" */
}

int todo_db_add(const todo_t *t)
{
    if (!s_items || s_count == TODO_MAX) {
        return -1;
    }
    todo_t n = *t;
    if (!n.id[0] || find_id(n.id) >= 0) {
        recid_new(n.id, sizeof(n.id));
    }
    n.sum = 0; /* new here: stamped when saved */
    s_items[s_count++] = n;
    /* New items go after equal ones. */
    return todo_db_resort(s_count - 1);
}

void todo_db_remove(int i)
{
    if (i >= 0 && i < s_count) {
        memmove(&s_items[i], &s_items[i + 1], (size_t)(s_count - i - 1) * sizeof(s_items[0]));
        s_count--;
    }
}

int todo_db_purge_done(void)
{
    int w = 0;
    for (int r = 0; r < s_count; r++) {
        if (!s_items[r].done) {
            s_items[w++] = s_items[r];
        }
    }
    int removed = s_count - w;
    s_count = w;
    return removed;
}

/* ---- Repeating ---- */

static const char *const s_freq[] = {"", "DAILY", "WEEKLY", "MONTHLY", "YEARLY"};

void todo_rep_make(int unit, int n, int32_t due, char *out, int cap)
{
    out[0] = '\0';
    if (unit < TODO_REP_DAY || unit > TODO_REP_YEAR) {
        return;
    }
    int k = snprintf(out, (size_t)cap, "FREQ=%s", s_freq[unit]);
    if (n > 1) {
        k += snprintf(out + k, (size_t)(cap - k), ";INTERVAL=%d", n);
    }
    int y, m, d;
    dt_civil_from_days(due == TODO_NO_DUE ? 0 : due, &y, &m, &d);
    if (d > 28 && (unit == TODO_REP_MONTH || (unit == TODO_REP_YEAR && m == 2))) {
        /* "The 31st": the last day there is in a shorter month (the rule alone would skip it) */
        if (unit == TODO_REP_YEAR) {
            k += snprintf(out + k, (size_t)(cap - k), ";BYMONTH=2");
        }
        k += snprintf(out + k, (size_t)(cap - k), ";BYMONTHDAY=28");
        for (int i = 29; i <= d; i++) {
            k += snprintf(out + k, (size_t)(cap - k), ",%d", i);
        }
        snprintf(out + k, (size_t)(cap - k), ";BYSETPOS=-1");
    }
}

bool todo_rep_read(const char *rule, int *unit, int *n)
{
    *unit = TODO_REP_NONE;
    *n = 1;
    if (!rule[0]) {
        return true;
    }
    for (int u = TODO_REP_DAY; u <= TODO_REP_YEAR; u++) {
        size_t l = strlen(s_freq[u]);
        if (!strncmp(rule, "FREQ=", 5) && !strncmp(rule + 5, s_freq[u], l) &&
            (!rule[5 + l] || rule[5 + l] == ';')) {
            const char *iv = strstr(rule, ";INTERVAL=");
            int k = iv ? atoi(iv + 10) : 1;
            /* ours, for one of the days that need more than the plain rule, or for another */
            static const int32_t days[] = {0, 365 * 2 + 59 /* February 29, 1972 */, 28, 29, 30};
            for (int i = 0; i < 5 && k >= 1 && k <= 999; i++) {
                char ours[TODO_REP_MAX];
                todo_rep_make(u, k, days[i], ours, sizeof(ours));
                if (!strcmp(ours, rule)) {
                    *unit = u;
                    *n = k;
                    return true;
                }
            }
        }
    }
    return false;
}

void todo_rep_text(const char *rule, char *out, int cap)
{
    static const char *const every[] = {"", "Every %d days", "Every %d weeks", "Every %d months",
                                        "Every %d years"};
    static const char *const one[] = {"", "Every day", "Every week", "Every month", "Every year"};
    int u, n;
    dbk_rule_t r;
    char until[24];
    if (todo_rep_read(rule, &u, &n)) {
        if (u == TODO_REP_NONE) {
            snprintf(out, (size_t)cap, "%s", tr("Never"));
        } else if (n > 1) {
            snprintf(out, (size_t)cap, tr(every[u]), n);
        } else {
            snprintf(out, (size_t)cap, "%s", tr(one[u]));
        }
    } else if (dbk_rule_parse(rule, &r, until, sizeof(until))) {
        dbk_rule_describe(&r, out, cap);
    } else {
        snprintf(out, (size_t)cap, "%s", tr("Custom"));
    }
}

/* One less to come: COUNT=5 becomes COUNT=4. */
static void count_less(char *rule, int32_t count)
{
    char *c = strstr(rule, "COUNT="), rest[TODO_REP_MAX];
    if (c && (c == rule || c[-1] == ';')) {
        snprintf(rest, sizeof(rest), "%s", c + strcspn(c, ";"));
        snprintf(c, (size_t)(TODO_REP_MAX - (c - rule)), "COUNT=%ld%s", (long)count - 1, rest);
    }
}

/* The date after this one, or TODO_NO_DUE: the rule has ended, or cannot be read. */
static int32_t next_date(const todo_t *t, int32_t today, int32_t *count)
{
    dbk_rule_t r;
    char until[24];
    int unit, n;
    if (!dbk_rule_parse(t->repeat, &r, until, sizeof(until)) || r.count == 1) {
        return TODO_NO_DUE;
    }
    *count = r.count;
    int32_t due = t->due == TODO_NO_DUE ? today : t->due;
    if (todo_rep_read(t->repeat, &unit, &n) && unit == TODO_REP_DAY && n > 1) {
        return today + n;
    }
    int32_t from = due + 1 > today ? due + 1 : today, last = from + 366 * 100;
    int y, m, d;
    if (strlen(until) >= 8 && sscanf(until, "%4d%2d%2d", &y, &m, &d) == 3) {
        int32_t end = dt_days_from_civil(y, m, d);
        last = end < last ? end : last;
    }
    int32_t next = from <= last ? dbk_rule_next(&r, due, -1, from, last) : INT32_MIN;
    return next == INT32_MIN ? TODO_NO_DUE : next;
}

int todo_db_tick(int i, int32_t today)
{
    todo_t *t = todo_db_get(i);
    if (!t) {
        return i;
    }
    int32_t count = 0, next = t->repeat[0] ? next_date(t, today, &count) : TODO_NO_DUE;
    t->done = true;
    if (next == TODO_NO_DUE) {
        t->repeat[0] = '\0'; /* that was the last one */
        return i;
    }
    todo_t copy = *t; /* what was done, and for when */
    copy.repeat[0] = copy.id[0] = '\0';
    recid_new(copy.id, sizeof(copy.id));
    memcpy(s_tick.copy, copy.id, sizeof(s_tick.copy));
    memcpy(s_tick.item, t->id, sizeof(s_tick.item));
    memcpy(s_tick.repeat, t->repeat, sizeof(s_tick.repeat));
    s_tick.due = t->due;
    t->done = false;
    t->due = next;
    if (count > 1) {
        count_less(t->repeat, count);
    }
    todo_db_resort(i);
    if (todo_db_add(&copy) < 0) { /* a full list: only the new date */
        LOG_W(TAG, "no room to keep what was done");
        s_tick.copy[0] = '\0';
    }
    return find_id(s_tick.item);
}

int todo_db_untick(int i)
{
    const todo_t *c = todo_db_get(i);
    if (!c || !s_tick.copy[0] || strcmp(c->id, s_tick.copy) != 0 || find_id(s_tick.item) < 0) {
        return -1;
    }
    todo_db_remove(i);
    s_tick.copy[0] = '\0';
    i = find_id(s_tick.item);
    s_items[i].due = s_tick.due;
    memcpy(s_items[i].repeat, s_tick.repeat, sizeof(s_tick.repeat));
    return todo_db_resort(i);
}

int todo_db_roll(int32_t today)
{
    int n = 0;
    for (int i = 0; s_writable && i < s_count; i++) {
        if (s_items[i].done && s_items[i].repeat[0]) {
            todo_db_tick(i, today);
            n++;
            i = -1; /* the order has changed; each round leaves one fewer */
        }
    }
    s_tick.copy[0] = '\0';
    return n;
}

/* {"id": "...", "name": "..."} */
static void parse_person(json_t *j, todo_t *t)
{
    char key[8], uid[RECID_MAX + 1] = "", name[PERSON_NAME] = "";
    if (!json_obj_begin(j)) {
        return;
    }
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "id") && json_peek(j) == JSON_STR) {
            json_get_str(j, uid, sizeof(uid));
        } else if (!strcmp(key, "name") && json_peek(j) == JSON_STR) {
            json_get_str(j, name, sizeof(name));
        } else {
            json_skip(j);
        }
    }
    t->who[0] = '\0';
    people_add(t->who, sizeof(t->who), strlen(uid) < RECID_MAX ? uid : "", name);
}

static bool parse_item(json_t *j, todo_t *t)
{
    memset(t, 0, sizeof(*t));
    t->priority = 1;
    t->due = TODO_NO_DUE;
    if (!json_obj_begin(j)) {
        return false;
    }
    char key[16];
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "text")) {
            json_get_str(j, t->text, sizeof(t->text));
        } else if (!strcmp(key, "id") && json_peek(j) == JSON_STR) {
            char id[RECID_MAX + 1];
            json_get_str(j, id, sizeof(id));
            if (strlen(id) < RECID_MAX) {
                memcpy(t->id, id, strlen(id) + 1); /* longer: replaced by a new one */
            }
        } else if (!strcmp(key, "changed") && json_peek(j) == JSON_STR) {
            char s[32];
            json_get_str(j, s, sizeof(s));
            t->changed = recid_parse_time(s);
        } else if (!strcmp(key, "done")) {
            json_get_bool(j, &t->done);
        } else if (!strcmp(key, "private")) {
            json_get_bool(j, &t->priv);
        } else if (!strcmp(key, "priority")) {
            int32_t p = 1;
            json_get_int(j, &p);
            t->priority = (uint8_t)(p < 1 ? 1 : p > 5 ? 5 : p);
        } else if (!strcmp(key, "repeat") && json_peek(j) == JSON_STR) {
            char r[TODO_REP_MAX + 1];
            json_get_str(j, r, sizeof(r));
            if (strlen(r) < TODO_REP_MAX) { /* a longer one would be cut: not kept */
                memcpy(t->repeat, r, strlen(r) + 1);
            }
        } else if (!strcmp(key, "contact") && json_peek(j) == JSON_OBJ) {
            parse_person(j, t);
        } else if (!strcmp(key, "due") && json_peek(j) == JSON_STR) {
            char s[16];
            int y, m, d;
            json_get_str(j, s, sizeof(s));
            if (dt_parse_iso_date(s, &y, &m, &d)) {
                t->due = dt_days_from_civil(y, m, d);
            }
        } else {
            json_skip(j);
        }
    }
    return !j->err;
}

/* The IDs read so far, while loading: a table of places in the list (+1), found by the
 * ID's checksum, so each new ID is not compared with every item before it. */
#define ID_SLOTS 4096 /* a power of two, well above TODO_MAX */
_Static_assert(ID_SLOTS >= 2 * TODO_MAX, "the ID table must never fill up");

/* Notes item `at`'s ID; false if an earlier item has it already. */
static bool note_id(uint16_t *slots, const char *id, int at)
{
    uint32_t h = crc32_update(0, id, (int)strlen(id));
    for (;; h++) {
        uint16_t *s = &slots[h & (ID_SLOTS - 1)];
        if (!*s) {
            *s = (uint16_t)(at + 1);
            return true;
        }
        if (!strcmp(s_items[*s - 1].id, id)) {
            return false;
        }
    }
}

int todo_db_load(void)
{
    s_count = 0;
    s_writable = s_items != NULL;
    size_t mark = os_app_heap_mark();
    char *text = s_items ? os_app_alloc_raw(FILE_MAX) : NULL; /* only while parsing */
    uint16_t *ids = text ? os_app_alloc(ID_SLOTS * sizeof(uint16_t)) : NULL;
    if (!ids) {
        os_app_heap_release(mark);
        s_writable = false;
        return 0;
    }
    int len = fs_read_file(TODO_FILE, text, FILE_MAX);
    if (len == HAL_FS_ENOENT) {
        os_app_heap_release(mark);
        return 0;
    }
    if (len < 0) {
        LOG_E(TAG, "cannot read %s (%d); list is read-only", TODO_FILE, len);
        s_writable = false;
        os_app_heap_release(mark);
        return 0;
    }
    json_t j;
    json_init(&j, text, (size_t)len);
    if (json_peek(&j) == JSON_NONE) {
        os_app_heap_release(mark);
        return 0; /* empty file */
    }
    json_arr_begin(&j);
    while (!j.err && json_arr_next(&j)) {
        todo_t t;
        if (!parse_item(&j, &t)) {
            break;
        }
        if (s_count == TODO_MAX) {
            LOG_E(TAG, "more than %d items; list is read-only", TODO_MAX);
            s_writable = false;
            break;
        }
        t.sum = content_sum(&t);
        if (!t.id[0] || !note_id(ids, t.id, s_count)) {
            recid_new(t.id, sizeof(t.id)); /* older file, or a copied item: written on save */
            note_id(ids, t.id, s_count);
        }
        s_items[s_count++] = t;
    }
    if (j.err || !json_at_end(&j)) {
        LOG_E(TAG, "%s is malformed; showing %d item(s) read-only", TODO_FILE, s_count);
        s_writable = false;
    }
    os_app_heap_release(mark);
    /* Keep the list sorted even if the file was not. */
    for (int i = 1; i < s_count; i++) {
        todo_db_resort(i);
    }
    return s_count;
}

/* {"id": ..., "text": ..., "done": ..., "priority": ..., "due": ..., "repeat": ...,
 * "private": true, "changed": ...} (the file and beams; all but the text, done and the
 * priority only when set) */
static void write_item(fs_writer_t *w, const todo_t *t)
{
    fs_writer_puts(w, "{");
    if (t->id[0]) {
        fs_writer_puts(w, "\"id\": ");
        json_write_str(w, t->id);
        fs_writer_puts(w, ", ");
    }
    fs_writer_puts(w, "\"text\": ");
    json_write_str(w, t->text);
    fs_writer_printf(w, ", \"done\": %s, \"priority\": %d", t->done ? "true" : "false",
                     t->priority);
    if (t->due != TODO_NO_DUE) {
        int y, m, d;
        char iso[12];
        dt_civil_from_days(t->due, &y, &m, &d);
        dt_format_iso_date(y, m, d, iso, sizeof(iso));
        fs_writer_printf(w, ", \"due\": \"%s\"", iso);
    }
    if (t->repeat[0]) {
        fs_writer_puts(w, ", \"repeat\": ");
        json_write_str(w, t->repeat);
    }
    if (t->priv) {
        fs_writer_puts(w, ", \"private\": true");
    }
    char when[24];
    if (recid_format_iso(t->changed, when, sizeof(when))) {
        fs_writer_printf(w, ", \"changed\": \"%s\"", when);
    }
    /* Last: a simple reader that knows no objects in objects has the rest by then. */
    char uid[RECID_MAX], name[PERSON_NAME];
    if (people_get(t->who, 0, uid, name)) {
        fs_writer_puts(w, ", \"contact\": {\"id\": ");
        json_write_str(w, uid);
        fs_writer_puts(w, ", \"name\": ");
        json_write_str(w, name);
        fs_writer_puts(w, "}");
    }
    fs_writer_puts(w, "}");
}

int todo_db_format(const todo_t *t, char *out, int cap)
{
    fs_writer_t w;
    fs_writer_open_mem(&w, out, cap);
    write_item(&w, t);
    fs_writer_puts(&w, "\n");
    int n = fs_writer_mem_end(&w);
    return n < 0 ? -1 : n;
}

bool todo_db_parse(const char *text, int len, todo_t *out)
{
    json_t j;
    json_init(&j, text, (size_t)len);
    return parse_item(&j, out) && json_at_end(&j) && out->text[0];
}

int todo_db_save(void)
{
    if (!s_writable) {
        return HAL_FS_EINVAL;
    }
    /* Items changed (or added) since loading get the time of the change. */
    int64_t now = recid_now();
    for (int i = 0; i < s_count; i++) {
        uint32_t sum = content_sum(&s_items[i]);
        if (sum != s_items[i].sum) {
            s_items[i].sum = sum;
            if (now) {
                s_items[i].changed = now;
            }
        }
    }
    fs_mkdirs(FS_DATA_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, TODO_FILE) == 0) {
        fs_writer_puts(&w, "[\n");
        for (int i = 0; i < s_count; i++) {
            fs_writer_puts(&w, "  ");
            write_item(&w, &s_items[i]);
            fs_writer_puts(&w, i + 1 < s_count ? ",\n" : "\n");
        }
        fs_writer_puts(&w, "]\n");
    }
    return fs_writer_commit(&w);
}
