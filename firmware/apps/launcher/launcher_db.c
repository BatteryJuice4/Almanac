/*
 * launcher_db.c — the launcher's categories (launcher_db.h).
 *
 * Apps are kept sorted by name so lookups are a binary search (thousands of apps).
 */
#include "apps/launcher/launcher_db.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/os.h"
#include "os/recid.h"
#include "ui/utf8.h"

#define TAG "launchdb"

typedef struct {
    char name[LDB_APP_NAME_MAX];
    int16_t cat; /* where it is: the user's choice, or placed from its own list */
    bool chosen; /* the user chose `cat` (possibly Unfiled) */
    bool favorite;
    int64_t seen;
} ldb_app_t;

static char (*s_cats)[LDB_CAT_NAME_MAX];
static int s_ncats;
static char (*s_deleted)[LDB_CAT_NAME_MAX]; /* deleted categories, oldest first */
static int s_ndeleted;
static ldb_app_t *s_apps;
static int s_napps, s_cap;
static bool s_writable, s_dirty;

/* The same name in any case ("Jeux" and "JEUX"; É and é too). */
static bool eq_ci(const char *a, const char *b)
{
    for (;;) {
        int la, lb;
        uint32_t p = utf8_decode(a, -1, &la), q = utf8_decode(b, -1, &lb);
        if (utf8_lower(p) != utf8_lower(q)) {
            return false;
        }
        if (!p) {
            return true;
        }
        a += la ? la : 1;
        b += lb ? lb : 1;
    }
}

/* ---- Apps ---------------------------------------------------------------------------- */

/* Index of `name`, or -(insertion point + 1). */
static int app_find(const char *name)
{
    int lo = 0, hi = s_napps - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = strcmp(s_apps[mid].name, name);
        if (c == 0) {
            return mid;
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return -(lo + 1);
}

/* The app's entry, added if `add` (NULL if missing and not added, or no room). */
static ldb_app_t *app_get(const char *name, bool add)
{
    int i = app_find(name);
    if (i >= 0) {
        return &s_apps[i];
    }
    if (!add || s_napps >= s_cap || !name[0] || strlen(name) >= LDB_APP_NAME_MAX) {
        return NULL;
    }
    i = -i - 1;
    memmove(&s_apps[i + 1], &s_apps[i], (size_t)(s_napps - i) * sizeof(s_apps[0]));
    s_napps++;
    memset(&s_apps[i], 0, sizeof(s_apps[i]));
    snprintf(s_apps[i].name, sizeof(s_apps[i].name), "%s", name);
    s_apps[i].cat = LDB_UNFILED;
    return &s_apps[i];
}

int launcher_db_app_cat(const char *app)
{
    int i = app_find(app);
    return i >= 0 ? s_apps[i].cat : LDB_UNFILED;
}

bool launcher_db_set_app_cat(const char *app, int cat)
{
    ldb_app_t *a = app_get(app, true);
    if (!a) {
        return false;
    }
    if (a->cat != cat || !a->chosen) {
        a->cat = (int16_t)cat;
        a->chosen = true;
        s_dirty = true;
    }
    return true;
}

bool launcher_db_app_chosen(const char *app)
{
    int i = app_find(app);
    return i >= 0 && s_apps[i].chosen;
}

void launcher_db_clear_app_cat(const char *app)
{
    int i = app_find(app);
    if (i >= 0 && s_apps[i].chosen) {
        s_apps[i].chosen = false;
        s_apps[i].cat = LDB_UNFILED; /* until launcher_db_place() */
        s_dirty = true;
    }
}

static int deleted_find(const char *name);
static int cat_append(const char *name);

/* The next name in a '\n'-separated list (into `out`); false at the end. */
static bool next_name(const char **p, char *out, size_t cap)
{
    while (**p == '\n') {
        (*p)++;
    }
    if (!**p) {
        return false;
    }
    const char *e = strchr(*p, '\n');
    size_t len = e ? (size_t)(e - *p) : strlen(*p);
    snprintf(out, cap, "%.*s", (int)(len < cap ? len : cap - 1), *p);
    *p += len;
    return true;
}

int launcher_db_place(const char *app, const char *cats)
{
    int i = app_find(app);
    if (i >= 0 && s_apps[i].chosen) {
        return s_apps[i].cat;
    }
    int cat = LDB_UNFILED;
    char name[LDB_CAT_NAME_MAX + 1];
    /* The first of its categories the user has... */
    for (const char *p = cats ? cats : ""; cat < 0 && next_name(&p, name, sizeof(name));) {
        cat = launcher_db_cat_find(name);
    }
    /* ...else the first one the user has not deleted, made now. */
    for (const char *p = cats ? cats : ""; cat < 0 && next_name(&p, name, sizeof(name));) {
        if (deleted_find(name) < 0) {
            cat = cat_append(name);
        }
    }
    ldb_app_t *a = i >= 0 ? &s_apps[i] : cat >= 0 ? app_get(app, true) : NULL;
    if (a) {
        a->cat = (int16_t)cat; /* (in memory: only the user's choices are saved) */
    }
    return cat;
}

int64_t launcher_db_app_seen(const char *app)
{
    int i = app_find(app);
    return i >= 0 ? s_apps[i].seen : 0;
}

bool launcher_db_touch(const char *app, int64_t now)
{
    int i = app_find(app);
    if (now == 0 || (i >= 0 && s_apps[i].seen)) {
        return true;
    }
    ldb_app_t *a = app_get(app, true);
    if (!a) {
        return false;
    }
    a->seen = now;
    s_dirty = true;
    return true;
}

bool launcher_db_favorite(const char *app)
{
    int i = app_find(app);
    return i >= 0 && s_apps[i].favorite;
}

void launcher_db_set_favorite(const char *app, bool on)
{
    ldb_app_t *a = app_get(app, on);
    if (a && a->favorite != on) {
        a->favorite = on;
        s_dirty = true;
    }
}

void launcher_db_forget(const char *app)
{
    int i = app_find(app);
    if (i >= 0) {
        memmove(&s_apps[i], &s_apps[i + 1], (size_t)(s_napps - i - 1) * sizeof(s_apps[0]));
        s_napps--;
        s_dirty = true;
    }
}

/* ---- Categories ---------------------------------------------------------------------- */

static int deleted_find(const char *name)
{
    for (int i = 0; i < s_ndeleted; i++) {
        if (eq_ci(s_deleted[i], name)) {
            return i;
        }
    }
    return -1;
}

static void deleted_unmark(const char *name)
{
    int i = deleted_find(name);
    if (i >= 0) {
        memmove(&s_deleted[i], &s_deleted[i + 1],
                (size_t)(s_ndeleted - i - 1) * LDB_CAT_NAME_MAX);
        s_ndeleted--;
        s_dirty = true;
    }
}

static void deleted_mark(const char *name)
{
    if (!s_deleted || deleted_find(name) >= 0) {
        return;
    }
    if (s_ndeleted == LDB_CAT_MAX) { /* full: forget the oldest */
        memmove(&s_deleted[0], &s_deleted[1], (size_t)(s_ndeleted - 1) * LDB_CAT_NAME_MAX);
        s_ndeleted--;
    }
    snprintf(s_deleted[s_ndeleted++], LDB_CAT_NAME_MAX, "%s", name);
    s_dirty = true;
}

bool launcher_db_cat_deleted(const char *name)
{
    return deleted_find(name) >= 0;
}

int launcher_db_cat_count(void)
{
    return s_ncats;
}

const char *launcher_db_cat_name(int cat)
{
    return cat >= 0 && cat < s_ncats ? s_cats[cat] : "Unfiled";
}

int launcher_db_cat_find(const char *name)
{
    for (int i = 0; i < s_ncats; i++) {
        if (eq_ci(s_cats[i], name)) {
            return i;
        }
    }
    return -1;
}

const char *launcher_db_cat_check(const char *name, int except)
{
    const char *p = name;
    while (*p == ' ') {
        p++;
    }
    if (!*p) {
        return "Type a name for the category.";
    }
    if (strlen(name) >= LDB_CAT_NAME_MAX) {
        return "That name is too long (20 characters at most).";
    }
    if (eq_ci(name, "All") || eq_ci(name, "Unfiled")) {
        return "\"All\" and \"Unfiled\" are already used by the launcher.";
    }
    int other = launcher_db_cat_find(name);
    if (other >= 0 && other != except) {
        return "There is already a category with that name.";
    }
    return NULL;
}

static int cat_append(const char *name)
{
    if (!s_cats || s_ncats >= LDB_CAT_MAX || launcher_db_cat_check(name, -1)) {
        return -1;
    }
    snprintf(s_cats[s_ncats], LDB_CAT_NAME_MAX, "%s", name);
    s_dirty = true;
    return s_ncats++;
}

int launcher_db_cat_add(const char *name)
{
    int cat = cat_append(name);
    if (cat >= 0) {
        deleted_unmark(name); /* made again by the user: apps may use it again */
    }
    return cat;
}

bool launcher_db_cat_rename(int cat, const char *name)
{
    if (cat < 0 || cat >= s_ncats || launcher_db_cat_check(name, cat)) {
        return false;
    }
    if (!eq_ci(s_cats[cat], name)) {
        /* Apps placed in it stay with it, and the old name is not made again. */
        for (int i = 0; i < s_napps; i++) {
            if (s_apps[i].cat == cat) {
                s_apps[i].chosen = true;
            }
        }
        deleted_mark(s_cats[cat]);
        deleted_unmark(name);
    }
    snprintf(s_cats[cat], LDB_CAT_NAME_MAX, "%s", name);
    s_dirty = true;
    return true;
}

void launcher_db_cat_remove(int cat)
{
    if (cat < 0 || cat >= s_ncats) {
        return;
    }
    deleted_mark(s_cats[cat]);
    memmove(&s_cats[cat], &s_cats[cat + 1], (size_t)(s_ncats - cat - 1) * LDB_CAT_NAME_MAX);
    s_ncats--;
    for (int i = 0; i < s_napps; i++) {
        if (s_apps[i].cat == cat) {
            s_apps[i].cat = LDB_UNFILED; /* back to its own list (launcher_db_place) */
            s_apps[i].chosen = false;
        } else if (s_apps[i].cat > cat) {
            s_apps[i].cat--;
        }
    }
    s_dirty = true;
}

/* ---- File ---------------------------------------------------------------------------- */

enum { P_COUNT, P_CATS, P_APPS };

/* One pass over the file: P_COUNT counts its apps into *count, P_CATS adds its
 * categories, P_APPS fills the apps (after P_CATS, so names match in any key order).
 * False if it is not a launcher file. */
static bool parse(const char *text, int len, int pass, int *count)
{
    json_t j;
    json_init(&j, text, (size_t)len);
    if (!json_obj_begin(&j)) {
        return false;
    }
    char key[16];
    while (json_obj_key(&j, key, sizeof(key))) {
        bool cats = !strcmp(key, "categories"), del = !strcmp(key, "deleted");
        if (pass == P_CATS && (cats || del) && json_peek(&j) == JSON_ARR) {
            json_arr_begin(&j);
            while (json_arr_next(&j)) {
                char name[LDB_CAT_NAME_MAX];
                if (json_peek(&j) == JSON_STR) {
                    json_get_str(&j, name, sizeof(name));
                    if (cats) {
                        cat_append(name); /* a bad or repeated name is left out */
                    } else if (name[0]) {
                        deleted_mark(name);
                    }
                } else {
                    json_skip(&j);
                }
            }
        } else if (pass != P_CATS && !strcmp(key, "apps") && json_peek(&j) == JSON_OBJ) {
            json_obj_begin(&j);
            char name[LDB_APP_NAME_MAX + 8];
            while (json_obj_key(&j, name, sizeof(name))) {
                if (pass == P_COUNT || json_peek(&j) != JSON_OBJ) {
                    if (pass == P_COUNT) {
                        (*count)++;
                    }
                    json_skip(&j); /* (an entry that is not an object is ignored) */
                    continue;
                }
                char cat[LDB_CAT_NAME_MAX + 8] = "", seen[32] = "";
                bool has_cat = false, fav = false;
                json_obj_begin(&j);
                char k2[16];
                while (json_obj_key(&j, k2, sizeof(k2))) {
                    if (!strcmp(k2, "category") && json_peek(&j) == JSON_STR) {
                        json_get_str(&j, cat, sizeof(cat));
                        has_cat = true;
                    } else if (!strcmp(k2, "seen") && json_peek(&j) == JSON_STR) {
                        json_get_str(&j, seen, sizeof(seen));
                    } else if (!strcmp(k2, "favorite") && json_peek(&j) == JSON_BOOL) {
                        json_get_bool(&j, &fav);
                    } else {
                        json_skip(&j);
                    }
                }
                /* "category": "" is the user's Unfiled; an unknown name counts as no
                 * choice (the app goes by its own list). */
                int c = cat[0] ? launcher_db_cat_find(cat) : -1;
                bool chosen = has_cat && (!cat[0] || c >= 0);
                int64_t t = seen[0] ? recid_parse_time(seen) : 0;
                ldb_app_t *a = (chosen || t || fav) ? app_get(name, true) : NULL;
                if (a) {
                    a->cat = (int16_t)c;
                    a->chosen = chosen;
                    a->seen = t;
                    a->favorite = fav;
                }
            }
        } else {
            json_skip(&j);
        }
    }
    return !j.err;
}

static char *read_file(int *len)
{
    hal_fs_entry_t st;
    if (hal_fs_stat(LAUNCHER_DB_FILE, &st) < 0) {
        *len = HAL_FS_ENOENT;
        return NULL;
    }
    char *buf = os_app_alloc(st.size + 1);
    if (!buf) {
        *len = HAL_FS_ENOSPC;
        return NULL;
    }
    *len = fs_read_file(LAUNCHER_DB_FILE, buf, (int)st.size + 1);
    return *len >= 0 ? buf : NULL;
}

bool launcher_db_load(int extra)
{
    s_cats = s_deleted = NULL;
    s_apps = NULL;
    s_ncats = s_ndeleted = s_napps = s_cap = 0;
    s_dirty = false;
    s_writable = hal_fs_mounted("/sd");
    int len, napps = 0;
    bool parsed = true;

    /* First pass: how many apps the file lists (its text is released after). */
    size_t mark = os_app_heap_mark();
    char *text = read_file(&len);
    bool have = text != NULL;
    if (have && !parse(text, len, P_COUNT, &napps)) {
        parsed = false;
    }
    os_app_heap_release(mark);
    if (!have && len != HAL_FS_ENOENT) {
        LOG_W(TAG, "cannot read %s (%d); categories are read-only", LAUNCHER_DB_FILE, len);
        s_writable = false;
    }

    s_cap = napps + (extra > 0 ? extra : 0) + 16;
    s_cats = os_app_alloc(LDB_CAT_MAX * LDB_CAT_NAME_MAX);
    s_deleted = os_app_alloc(LDB_CAT_MAX * LDB_CAT_NAME_MAX);
    s_apps = os_app_alloc((size_t)s_cap * sizeof(s_apps[0]));
    if (!s_cats || !s_deleted || !s_apps) {
        os_app_heap_release(mark);
        s_cats = s_deleted = NULL;
        s_apps = NULL;
        s_cap = 0;
        s_writable = false;
        return false;
    }
    if (have && parsed) {
        size_t m2 = os_app_heap_mark();
        text = read_file(&len);
        parsed = text && parse(text, len, P_CATS, NULL) && parse(text, len, P_APPS, NULL);
        for (int c = 0; c < s_ncats; c++) {
            deleted_unmark(s_cats[c]); /* (a hand-edited file may list both) */
        }
        os_app_heap_release(m2);
    }
    if (have && !parsed) {
        LOG_W(TAG, "%s is not valid; categories are read-only", LAUNCHER_DB_FILE);
        s_ncats = s_ndeleted = s_napps = 0;
        s_writable = false;
    }
    s_dirty = false;
    return true;
}

bool launcher_db_writable(void)
{
    return s_writable;
}

bool launcher_db_dirty(void)
{
    return s_dirty;
}

int launcher_db_save(void)
{
    if (!s_writable || !s_apps) {
        return HAL_FS_EINVAL;
    }
    fs_mkdirs(FS_DATA_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, LAUNCHER_DB_FILE) == 0) {
        fs_writer_puts(&w, "{\n  \"categories\": [");
        for (int i = 0; i < s_ncats; i++) {
            fs_writer_puts(&w, i ? ", " : "");
            json_write_str(&w, s_cats[i]);
        }
        if (s_ndeleted) {
            fs_writer_puts(&w, "],\n  \"deleted\": [");
            for (int i = 0; i < s_ndeleted; i++) {
                fs_writer_puts(&w, i ? ", " : "");
                json_write_str(&w, s_deleted[i]);
            }
        }
        fs_writer_puts(&w, "],\n  \"apps\": {");
        bool first = true;
        for (int i = 0; i < s_napps; i++) {
            const ldb_app_t *a = &s_apps[i];
            char seen[32];
            bool has_seen = recid_format_iso(a->seen, seen, sizeof(seen));
            if (!a->chosen && !has_seen && !a->favorite) {
                continue;
            }
            fs_writer_puts(&w, first ? "\n    " : ",\n    ");
            first = false;
            json_write_str(&w, a->name);
            fs_writer_puts(&w, ": {");
            if (a->chosen) {
                fs_writer_puts(&w, "\"category\": ");
                json_write_str(&w, a->cat >= 0 ? s_cats[a->cat] : "");
            }
            if (has_seen) {
                fs_writer_puts(&w, a->chosen ? ", \"seen\": " : "\"seen\": ");
                json_write_str(&w, seen);
            }
            if (a->favorite) {
                fs_writer_puts(&w, a->chosen || has_seen ? ", \"favorite\": true" : "\"favorite\": true");
            }
            fs_writer_puts(&w, "}");
        }
        fs_writer_puts(&w, first ? "}\n}\n" : "\n  }\n}\n");
    }
    int rc = fs_writer_commit(&w);
    if (rc == 0) {
        s_dirty = false;
    }
    return rc;
}
