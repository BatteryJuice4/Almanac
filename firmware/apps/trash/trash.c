/* trash.c — see trash.h. */
#include "apps/trash/trash.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/memo/memo_db.h"
#include "apps/messages/msg_log.h"
#include "apps/sketch/sketch_db.h"
#include "apps/todo/todo_db.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/recid.h"
#include "os/vtext.h"
#include "os/tr.h"
#include "ui/form.h"
#include "ui/utf8.h"

#define TAG        "trash"
#define PRIVATE    "private-"
#define STAMP_LEN  15 /* 20261213T101500 */
#define LINE_MAX_  512
#define CLOCK_SET  1577836800 /* 2020: an earlier time is a clock that was never set */

static const struct {
    const char *key, *ext, *name;
    const char *dir; /* where its file belongs, or NULL: a record in its app's file */
} s_kind[TRASH_KINDS] = {
    [TRASH_MEMO] = {"memo", ".md", "Memo", MEMO_DIR},
    [TRASH_TODO] = {"todo", ".jsonl", "To do", NULL},
    [TRASH_CONTACT] = {"contact", ".vcf", "Address", NULL},
    [TRASH_EVENT] = {"event", ".ics", "Event", NULL},
    [TRASH_SKETCH] = {"sketch", ".png", "Sketch", SKETCH_DIR},
    [TRASH_PHOTO] = {"photo", "", "Photo", "/sd/PDA/photos"},
    [TRASH_VOICE] = {"voice", ".wav", "Recording", "/sd/PDA/voice"},
    [TRASH_TEXTS] = {"texts", ".jsonl", "Texts", NULL},
};

const char *trash_kind_name(int kind)
{
    return kind >= 0 && kind < TRASH_KINDS ? s_kind[kind].name : "";
}

static void path_of(const char *name, char *out, int cap)
{
    snprintf(out, (size_t)cap, TRASH_DIR "/%s", name);
}

/* ---- Names ---- */

static void purge(void);

/* The last delete, for its app's Undo (trash.h). */
static char s_undo[TRASH_UNDO_MAX][HAL_FS_NAME_MAX]; /* names in TRASH_DIR */
static char s_undo_from[HAL_FS_PATH_MAX];            /* where the one moved file was */
static int s_undo_n = -1;                             /* -1: nothing to undo, or too much */

static void undo_note(const char *path, const char *from)
{
    if (s_undo_n < 0) {
        return;
    }
    if (s_undo_n >= TRASH_UNDO_MAX || (from && s_undo_from[0])) {
        s_undo_n = -1; /* too much to keep: no undo */
        return;
    }
    const char *base = strrchr(path, '/');
    snprintf(s_undo[s_undo_n++], HAL_FS_NAME_MAX, "%s", base ? base + 1 : path);
    if (from) {
        snprintf(s_undo_from, sizeof(s_undo_from), "%s", from);
    }
}

void trash_undo_begin(void)
{
    s_undo_n = 0;
    s_undo_from[0] = '\0';
}

bool trash_undo(void)
{
    if (s_undo_n <= 0) {
        s_undo_n = -1;
        return false;
    }
    bool ok = true;
    for (int i = 0; i < s_undo_n; i++) {
        char path[HAL_FS_PATH_MAX];
        path_of(s_undo[i], path, sizeof(path));
        int rc = s_undo_from[0] && i == 0 && !fs_exists(s_undo_from)
                     ? hal_fs_rename(path, s_undo_from)
                 : s_undo_from[0] ? HAL_FS_EEXIST /* a new one has its name: it stays here */
                                  : hal_fs_remove(path);
        ok = ok && rc >= 0;
    }
    s_undo_n = -1;
    return ok;
}

/* A name nothing here has yet: `rest` is what follows the time. */
static bool new_path(const char *rest, char *out, int cap)
{
    fs_mkdirs(TRASH_DIR);
    int64_t now = hal_rtc_get();
    for (int i = 0; i < 1000; i++) { /* several in one second: the next ones */
        char at[24];
        dt_t t;
        dt_from_secs(now + i, &t);
        snprintf(at, sizeof(at), "%04d%02d%02dT%02d%02d%02d", t.year % 10000, t.month % 100,
                 t.day % 100, t.hour % 100, t.min % 100, t.sec % 100);
        snprintf(out, (size_t)cap, TRASH_DIR "/%s-%s", at, rest);
        if (!fs_exists(out)) {
            return true;
        }
    }
    return false;
}

static int digits(const char *s, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (!isdigit((unsigned char)s[i])) {
            return -1;
        }
        v = v * 10 + (s[i] - '0');
    }
    return v;
}

bool trash_parse_name(const char *name, trash_item_t *out)
{
    memset(out, 0, sizeof(*out));
    if (strlen(name) <= STAMP_LEN + 1 || strlen(name) >= sizeof(out->name) || name[8] != 'T' ||
        name[STAMP_LEN] != '-') {
        return false;
    }
    dt_t t;
    memset(&t, 0, sizeof(t));
    int y = digits(name, 4), mo = digits(name + 4, 2), d = digits(name + 6, 2);
    int h = digits(name + 9, 2), mi = digits(name + 11, 2), s = digits(name + 13, 2);
    if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > dt_days_in_month(y, mo) || h < 0 || h > 23 ||
        mi < 0 || mi > 59 || s < 0 || s > 59) {
        return false;
    }
    out->when = (int64_t)dt_days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
    const char *p = name + STAMP_LEN + 1;
    out->priv = !strncmp(p, PRIVATE, strlen(PRIVATE));
    p += out->priv ? strlen(PRIVATE) : 0;
    for (int k = 0; k < TRASH_KINDS; k++) {
        size_t n = strlen(s_kind[k].key);
        if (strncmp(p, s_kind[k].key, n) != 0 || (p[n] != '-' && p[n] != '.')) {
            continue;
        }
        out->kind = (uint8_t)k;
        snprintf(out->name, sizeof(out->name), "%s", name);
        return true;
    }
    return false;
}

/* The name a moved file had: what follows "<time>-[private-]<kind>-". */
static const char *own_name(const trash_item_t *it)
{
    const char *p = it->name + STAMP_LEN + 1 + (it->priv ? strlen(PRIVATE) : 0) +
                    strlen(s_kind[it->kind].key);
    return *p == '-' ? p + 1 : p;
}

/* ---- Deleting ---- */

/* Something is being deleted: once a day, what is too old goes. */
static void purge_daily(void)
{
    static int32_t done_on;
    int32_t day = dt_day_of(hal_rtc_get());
    if (day != done_on) {
        done_on = day;
        purge();
    }
}

bool trash_gone_for_good(void)
{
    return ui_alert(UI_ALERT_WARNING, "Trash",
                    "Couldn't move it to Trash. The SD card may be full. Delete it permanently?",
                    "Delete|Cancel") == 0;
}

bool trash_file(trash_kind_t kind, const char *path, bool priv)
{
    purge_daily();
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char rest[HAL_FS_NAME_MAX + 32], to[HAL_FS_PATH_MAX];
    int room = HAL_FS_NAME_MAX - 1 - (STAMP_LEN + 1);
    int n = snprintf(rest, sizeof(rest), "%s%s-", priv ? PRIVATE : "", s_kind[kind].key);
    const char *ext = strrchr(base, '.');
    ext = ext && strlen(ext) < 8 ? ext : "";
    int stem = (int)(strlen(base) - strlen(ext));
    if (stem > room - n - (int)strlen(ext)) { /* a long name: its start will do */
        stem = room - n - (int)strlen(ext);
        while (stem > 0 && ((unsigned char)base[stem] & 0xC0) == 0x80) {
            stem--; /* whole characters */
        }
    }
    snprintf(rest + n, sizeof(rest) - (size_t)n, "%.*s%s", stem, base, ext);
    if (!new_path(rest, to, sizeof(to))) {
        return false;
    }
    int rc = hal_fs_rename(path, to);
    if (rc < 0) {
        LOG_W(TAG, "%s: not moved (%d)", path, rc);
    } else {
        undo_note(to, path);
    }
    return rc >= 0;
}

bool trash_memo(int i)
{
    char path[HAL_FS_PATH_MAX];
    snprintf(path, sizeof(path), MEMO_DIR "/%s", memo_db_name(i));
    return trash_file(TRASH_MEMO, path, memo_db_private(i));
}

bool trash_sketch(int i)
{
    char path[HAL_FS_PATH_MAX];
    snprintf(path, sizeof(path), SKETCH_DIR "/%s", sketch_db_name(i));
    return trash_file(TRASH_SKETCH, path, false);
}

static char s_rec_path[HAL_FS_PATH_MAX]; /* the record file being written */

/* Starts the file for a record; its writer is then filled and committed. */
static bool record_open(fs_writer_t *w, trash_kind_t kind, bool priv)
{
    char rest[48];
    purge_daily();
    snprintf(rest, sizeof(rest), "%s%s%s", priv ? PRIVATE : "", s_kind[kind].key, s_kind[kind].ext);
    return new_path(rest, s_rec_path, sizeof(s_rec_path)) && fs_writer_open(w, s_rec_path) == 0;
}

static bool record_close(fs_writer_t *w, bool ok)
{
    if (!ok) {
        fs_writer_abort(w);
        return false;
    }
    if (fs_writer_commit(w) != 0) {
        return false;
    }
    undo_note(s_rec_path, NULL);
    return true;
}

bool trash_begin(trash_kind_t kind, bool priv, fs_writer_t *w)
{
    return record_open(w, kind, priv);
}

bool trash_end(fs_writer_t *w, bool ok)
{
    return record_close(w, ok);
}

const char *trash_last_path(void)
{
    return s_rec_path;
}

static bool put_todo(fs_writer_t *w, const todo_t *t)
{
    char line[TODO_LINE_MAX]; /* every character escaped */
    int n = todo_db_format(t, line, sizeof(line));
    if (n < 0) {
        return false;
    }
    for (int i = 0; i < n; i++) { /* one line each */
        if (line[i] == '\n' || line[i] == '\r') {
            line[i] = ' ';
        }
    }
    fs_writer_put(w, line, n);
    fs_writer_put(w, "\n", 1);
    return true;
}

bool trash_todo(int i)
{
    const todo_t *t = todo_db_get(i);
    fs_writer_t w;
    return t && record_open(&w, TRASH_TODO, t->priv) && record_close(&w, put_todo(&w, t));
}

bool trash_todos_done(void)
{
    /* Private ones apart: the file's name says whether what is in it is private. */
    bool ok = true;
    for (int priv = 0; priv < 2; priv++) {
        fs_writer_t w;
        bool open = false, good = true;
        for (int i = 0; i < todo_db_count() && ok && good; i++) {
            const todo_t *t = todo_db_get(i);
            if (!t->done || t->priv != (priv != 0)) {
                continue;
            }
            if (!open) {
                open = ok = record_open(&w, TRASH_TODO, priv != 0);
            }
            good = ok && put_todo(&w, t);
        }
        if (open) {
            ok = record_close(&w, good);
        }
    }
    return ok;
}

bool trash_contact(int rec)
{
    fs_writer_t w;
    return record_open(&w, TRASH_CONTACT, addr_db_private(rec)) &&
           record_close(&w, addr_db_write(rec, &w));
}

bool trash_event(int i)
{
    const dbk_event_t *e = dbk_db_get(i);
    fs_writer_t w;
    return e && record_open(&w, TRASH_EVENT, (e->flags & DBK_F_PRIVATE) != 0) &&
           record_close(&w, dbk_db_write(i, &w));
}

/* ---- The list ---- */

static int newest_first(const void *a, const void *b)
{
    return strcmp(((const trash_item_t *)b)->name, ((const trash_item_t *)a)->name);
}

int trash_delete(const trash_item_t *it)
{
    char path[HAL_FS_PATH_MAX];
    path_of(it->name, path, sizeof(path));
    int rc = hal_fs_remove(path);
    return rc == HAL_FS_ENOENT ? 0 : rc;
}

/* Deletes the files whose time is up, a few at a time (the folder isn't changed while it
 * is read). One deleted before the clock was set gets its 30 days from now. */
static void purge(void)
{
    int64_t now = recid_now();
    if (now == 0) {
        return;
    }
    enum { BATCH = 8 };
    int got = BATCH;
    for (int round = 0; got == BATCH && round < 1000; round++) {
        trash_item_t old[BATCH];
        hal_fs_entry_t e;
        int dh = hal_fs_dir_open(TRASH_DIR);
        if (dh < 0) {
            return;
        }
        got = 0;
        while (got < BATCH && hal_fs_dir_read(dh, &e) == 1) {
            if (!e.is_dir && trash_parse_name(e.name, &old[got]) &&
                (old[got].when < CLOCK_SET || now - old[got].when > TRASH_DAYS * 86400LL)) {
                got++;
            }
        }
        hal_fs_dir_close(dh);
        for (int i = 0; i < got; i++) {
            int rc;
            if (old[i].when < CLOCK_SET) {
                char from[HAL_FS_PATH_MAX], to[HAL_FS_PATH_MAX];
                path_of(old[i].name, from, sizeof(from));
                rc = new_path(old[i].name + STAMP_LEN + 1, to, sizeof(to)) ? hal_fs_rename(from, to)
                                                                           : HAL_FS_EIO;
            } else {
                rc = trash_delete(&old[i]);
            }
            if (rc < 0) {
                return; /* a card that can't be written: not again and again */
            }
        }
    }
}

int trash_scan(trash_item_t *out, int cap)
{
    purge();
    int dh = out ? hal_fs_dir_open(TRASH_DIR) : -1;
    if (dh < 0) {
        return 0;
    }
    int n = 0;
    hal_fs_entry_t e;
    while (n < cap && hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir && trash_parse_name(e.name, &out[n])) {
            out[n++].size = e.size;
        }
    }
    hal_fs_dir_close(dh);
    qsort(out, (size_t)n, sizeof(out[0]), newest_first);
    return n;
}

/* One line, cut to whole characters. */
static void put_title(char *out, int cap, const char *s)
{
    int n = 0;
    while (s[n] && s[n] != '\n' && n < cap - 1) {
        n++;
    }
    while (n > 0 && s[n] && ((unsigned char)s[n] & 0xC0) == 0x80) {
        n--;
    }
    memmove(out, s, (size_t)n);
    out[n] = '\0';
}

static void vtext_title(const trash_item_t *it, const char *path, char *out, int cap)
{
    char line[LINE_MAX_], date[16] = "";
    vt_reader_t r;
    if (vt_open(&r, path, line, sizeof(line)) < 0) {
        return;
    }
    int depth = 0;
    while (vt_next(&r)) {
        if (r.bad) {
            continue;
        }
        if (!strcmp(r.name, "BEGIN")) {
            depth = !strcmp(r.value, "VEVENT") || !strcmp(r.value, "VCARD") ? 1 : depth ? depth + 1 : 0;
        } else if (!strcmp(r.name, "END")) {
            depth -= depth > 0;
            if (depth == 0 && out[0]) {
                break; /* the first event is the series */
            }
        } else if (depth == 1 && it->kind == TRASH_EVENT && !strcmp(r.name, "DTSTART")) {
            int y = digits(r.value, 4), m = y < 0 ? -1 : digits(r.value + 4, 2);
            int d = m < 1 || m > 12 ? -1 : digits(r.value + 6, 2);
            if (d >= 1 && d <= 31) {
                dt_format_date_short(y, m, d, date, sizeof(date));
            }
        } else if (depth == 1 && (!strcmp(r.name, "SUMMARY") || !strcmp(r.name, "FN") ||
                                  (!strcmp(r.name, "ORG") && !out[0]))) {
            char text[128];
            if (vt_component(r.value, 0, text, sizeof(text)) < 0) {
                snprintf(text, sizeof(text), "%.120s", r.value);
            }
            if (text[0]) {
                put_title(out, cap, text);
            }
        }
    }
    vt_close(&r);
    if (date[0] && out[0]) {
        char both[160];
        snprintf(both, sizeof(both), "%s: %s", date, out);
        put_title(out, cap, both);
    }
}

/* "+44 7700 900123: See you there", or "3 texts: +44 7700 900123". */
static void texts_title(const char *path, char *out, int cap)
{
    fs_reader_t r;
    char line[LINE_MAX_], text[96], first[96] = "";
    int n = 0, len;
    if (fs_reader_open(&r, path) != 0) {
        return;
    }
    while ((len = fs_reader_line(&r, line, sizeof(line))) >= 0) {
        msg_line_t l = {.text = text, .cap = sizeof(text)};
        if (len > 0 && msg_log_parse(line, len, &l) && n++ == 0) {
            snprintf(first, sizeof(first), "%.30s: %.60s", l.num, text);
            first[utf8_clip(first, (int)strlen(first))] = '\0';
        }
    }
    fs_reader_close(&r);
    if (n > 1) {
        char *colon = strchr(first, ':');
        if (colon) {
            *colon = '\0';
        }
        char both[160];
        snprintf(both, sizeof(both), tr("%d texts: %s"), n, first);
        put_title(out, cap, both);
    } else {
        put_title(out, cap, first);
    }
}

void trash_title(const trash_item_t *it, char *out, int cap)
{
    char path[HAL_FS_PATH_MAX];
    path_of(it->name, path, sizeof(path));
    out[0] = '\0';
    fs_reader_t r;
    char line[LINE_MAX_];
    if (it->kind == TRASH_MEMO) {
        if (fs_reader_open(&r, path) == 0) {
            while (!out[0] && fs_reader_line(&r, line, sizeof(line)) >= 0) {
                if (strncmp(line, MEMO_PRIVATE_MARK, strlen(MEMO_PRIVATE_MARK)) != 0) {
                    char t[MEMO_TITLE_MAX];
                    memo_title_of(line, t, sizeof(t));
                    put_title(out, cap, line[strspn(line, " \t\r")] ? t : "");
                }
            }
            fs_reader_close(&r);
        }
    } else if (it->kind == TRASH_TODO) {
        if (fs_reader_open(&r, path) == 0) {
            int n = 0, len;
            todo_t t;
            while ((len = fs_reader_line(&r, line, sizeof(line))) >= 0) {
                if (len > 0 && n++ == 0 && todo_db_parse(line, len, &t)) {
                    put_title(out, cap, t.text);
                }
            }
            fs_reader_close(&r);
            if (n > 1) {
                char both[TODO_TEXT_MAX + 32];
                snprintf(both, sizeof(both), tr("%d items: %s"), n, out);
                put_title(out, cap, both);
            }
        }
    } else if (it->kind == TRASH_TEXTS) {
        texts_title(path, out, cap);
    } else if (it->kind == TRASH_CONTACT || it->kind == TRASH_EVENT) {
        vtext_title(it, path, out, cap);
    } else {
        put_title(out, cap, own_name(it));
        char *dot = strrchr(out, '.');
        if (dot && dot > out) {
            *dot = '\0';
        }
    }
    if (!out[0]) {
        put_title(out, cap, "(Unnamed)");
    }
}

/* ---- Putting back ---- */

static int file_back(const trash_item_t *it, const char *from)
{
    const char *dir = s_kind[it->kind].dir, *name = own_name(it);
    const char *ext = strrchr(name, '.');
    ext = ext ? ext : "";
    int stem = (int)(strlen(name) - strlen(ext));
    fs_mkdirs(dir);
    char to[HAL_FS_PATH_MAX];
    snprintf(to, sizeof(to), "%s/%s", dir, name);
    for (int i = 2; fs_exists(to); i++) { /* a new one has the name by now */
        if (i > 999) {
            return HAL_FS_EEXIST;
        }
        snprintf(to, sizeof(to), "%s/%.*s-%d%s", dir, stem, name, i, ext);
    }
    return hal_fs_rename(from, to);
}

static int todos_back(const char *from)
{
    if (!todo_db_init() || todo_db_load() < 0 || !todo_db_writable()) {
        return HAL_FS_EIO;
    }
    fs_reader_t r;
    int rc = fs_reader_open(&r, from), len;
    if (rc < 0) {
        return rc;
    }
    char line[TODO_LINE_MAX];
    int added = 0;
    while (rc == 0 && (len = fs_reader_line(&r, line, sizeof(line))) >= 0) {
        todo_t t;
        if (len > 0) {
            rc = !todo_db_parse(line, len, &t) ? HAL_FS_EINVAL
                 : todo_db_add(&t) < 0         ? HAL_FS_ENOSPC
                                               : 0;
            added += rc == 0;
        }
    }
    fs_reader_close(&r);
    return rc < 0 ? rc : added ? todo_db_save() : HAL_FS_EINVAL;
}

static int text_back(const trash_item_t *it, const char *from)
{
    hal_fs_entry_t e;
    int rc = hal_fs_stat(from, &e);
    if (rc < 0) {
        return rc;
    }
    char *text = os_app_alloc_raw((size_t)e.size + 1);
    if (!text) {
        return HAL_FS_ENOSPC;
    }
    int len = fs_read_file(from, text, (int)e.size + 1);
    if (len < 0) {
        return len;
    }
    if (it->kind == TRASH_CONTACT) {
        return addr_db_import(text, len);
    }
    rc = dbk_db_import(text, len, NULL, 0);
    if (rc >= 0) {
        dbk_arm_alarm(); /* it may have a reminder */
    }
    return rc;
}

int trash_put_back(const trash_item_t *it)
{
    char from[HAL_FS_PATH_MAX];
    path_of(it->name, from, sizeof(from));
    if (s_kind[it->kind].dir) {
        return file_back(it, from);
    }
    size_t mark = os_app_heap_mark();
    int rc;
    if (it->kind == TRASH_TEXTS) {
        char *a = os_app_alloc_raw(MSG_LOG_LINE), *b = os_app_alloc_raw(MSG_LOG_LINE);
        rc = a && b ? msg_log_merge(from, a, b) : HAL_FS_ENOSPC;
    } else {
        rc = it->kind == TRASH_TODO ? todos_back(from) : text_back(it, from);
    }
    os_app_heap_release(mark);
    return rc < 0 ? rc : trash_delete(it);
}
