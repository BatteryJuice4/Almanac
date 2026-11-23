#include "apps/todo/todo_db.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/os.h"

#define TAG "todo"

#define FILE_MAX (TODO_MAX * (TODO_TEXT_MAX + 64) + 64)

static todo_t *s_items; /* TODO_MAX items on the app heap */
static int s_count;
static bool s_writable = true;

bool todo_db_init(void)
{
    s_count = 0;
    s_items = os_app_alloc(TODO_MAX * sizeof(todo_t));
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

int todo_db_add(const todo_t *t)
{
    if (!s_items || s_count == TODO_MAX) {
        return -1;
    }
    s_items[s_count++] = *t;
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
        } else if (!strcmp(key, "done")) {
            json_get_bool(j, &t->done);
        } else if (!strcmp(key, "private")) {
            json_get_bool(j, &t->priv);
        } else if (!strcmp(key, "priority")) {
            int32_t p = 1;
            json_get_int(j, &p);
            t->priority = (uint8_t)(p < 1 ? 1 : p > 5 ? 5 : p);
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

int todo_db_load(void)
{
    s_count = 0;
    s_writable = s_items != NULL;
    size_t mark = os_app_heap_mark();
    char *text = s_items ? os_app_alloc(FILE_MAX) : NULL; /* only while parsing */
    if (!text) {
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

/* {"text": ..., "done": ..., "priority": ..., "due": ..., "private": true} (the file and
 * beams; "due" and "private" only when set) */
static void write_item(fs_writer_t *w, const todo_t *t)
{
    fs_writer_puts(w, "{\"text\": ");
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
    if (t->priv) {
        fs_writer_puts(w, ", \"private\": true");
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
