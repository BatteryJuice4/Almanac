/*
 * files — Files: the memory card's folders and files (docs/decisions.md 2026-12-08).
 *
 * The folder's contents, folders first; the popup at the top goes back up to any folder
 * above. Tapping a folder opens it; tapping a file opens it in the app that keeps it
 * (os_app_t.open_file: memos, books, photos), shows it if it is text (the first
 * VIEW_MAX bytes), or else says what it is. Holding a row gives Open, Rename, Copy, Cut,
 * Delete and Info; the File menu has the same and New Folder and Paste Here. Copy and
 * Cut remember one file or folder until it is pasted into another folder (a name in use
 * gets " copy"). Names starting with '.' (the apps' caches) are hidden unless Options >
 * Show Hidden Files. Only the card: internal flash holds the system's own files.
 *
 * Everything but the folder being shown lives on the app heap; the folder is kept while
 * the device runs, so coming back from Memo Pad or Reader lands in the same place.
 */
#include "apps/files/files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "hal.h"
#include "os/open.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/late.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/textcmp.h"
#include "pda.h"

#define ROOT      "/sd"
#define MAX_FILES 1000
#define MAX_DEPTH 12   /* folders below the one deleted or copied */
#define VIEW_MAX  16384
#define CRUMBS    10

typedef struct {
    char name[HAL_FS_NAME_MAX];
    uint32_t size, mtime;
    bool dir;
} fent_t;

typedef struct {
    fent_t *f;
    const char **names;
    int n;
    char status[32];
    char crumb_txt[CRUMBS][HAL_FS_NAME_MAX];
    const char *crumbs[CRUMBS];
    int ncrumbs;
    char path[HAL_FS_PATH_MAX + HAL_FS_NAME_MAX]; /* scratch for a chosen entry */
    char *view;                                   /* VIEW_MAX + 1 bytes */
    uint8_t copybuf[2048];
} files_t;

static files_t *s;
static char s_cwd[HAL_FS_PATH_MAX] = ROOT;     /* kept across visits */
static char s_clip[HAL_FS_PATH_MAX];           /* Copy / Cut: what to paste */
static bool s_clip_cut;
static int s_sort;                             /* 0 name, 1 newest, 2 largest */
static bool s_hidden;

enum { ID_PATH = 1, ID_LIST, ID_UP, ID_NEW, ID_PASTE, ID_STATUS };
enum {
    CMD_OPEN = 1,
    CMD_RENAME,
    CMD_COPY,
    CMD_CUT,
    CMD_DELETE,
    CMD_INFO,
    CMD_NEWDIR,
    CMD_PASTE,
    CMD_BY_NAME,
    CMD_BY_DATE,
    CMD_BY_SIZE,
    CMD_HIDDEN
};

static void draw_row(int i, ui_rect_t r, bool sel);
static ui_list_t s_list = {NULL, 0, -1, 0, draw_row};
static ui_list_t s_crumb_list = {NULL, 0, 0, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_PATH, UI_POPUP, 0, {4, 18, 232, 16}, "Card", NULL, 0, &s_crumb_list, UI_A_WIDE},
    {ID_LIST, UI_LIST, UI_F_HOLD, {0, 36, 240, 182}, NULL, NULL, 0, &s_list, UI_A_FILL},
    {ID_UP, UI_BUTTON, 0, {4, 222, 30, 16}, "Up", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_NEW, UI_BUTTON, 0, {38, 222, 72, 16}, "New Folder", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_PASTE, UI_BUTTON, UI_F_HIDDEN, {114, 222, 40, 16}, "Paste", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_STATUS, UI_LABEL, UI_F_RIGHT, {156, 225, 80, 11}, "", &ui_font_small, 0, NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_file_items[] = {
    {CMD_OPEN, "Open", 'O'},           {CMD_RENAME, "Rename...", 'R'},
    {CMD_COPY, "Copy", 'C'},           {CMD_CUT, "Cut", 'X'},
    {CMD_DELETE, "Delete...", 'D'},    {CMD_INFO, "Info", 'I'},
    {0, NULL, 0},                      {CMD_NEWDIR, "New Folder...", 'N'},
    {CMD_PASTE, "Paste Here", 'P'},
};
static ui_menu_item_t s_opt_items[] = {
    {CMD_BY_NAME, "Sort by Name", 0},
    {CMD_BY_DATE, "Sort by Date", 0},
    {CMD_BY_SIZE, "Sort by Size", 0},
    {0, NULL, 0},
    {CMD_HIDDEN, "Show Hidden Files", 'H'},
};
static const ui_menu_t s_menus[] = {{"File", s_file_items, 9}, {"Options", s_opt_items, 5}};
static const ui_menubar_t s_menubar = {s_menus, 2};

static ui_form_t s_form = {
    .title = "Files",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
};

/* ---- Helpers --------------------------------------------------------------------------- */

static void size_text(uint32_t b, char *out, int cap)
{
    if (b < 1024) {
        snprintf(out, (size_t)cap, "%lu B", (unsigned long)b);
    } else if (b < 1024u * 1024u) {
        snprintf(out, (size_t)cap, "%lu KB", (unsigned long)((b + 1023) / 1024));
    } else {
        unsigned long t = (unsigned long)(((uint64_t)b * 10 + 1024 * 1024 / 2) / (1024 * 1024));
        snprintf(out, (size_t)cap, "%lu.%lu MB", t / 10, t % 10);
    }
}

static bool join(char *out, size_t cap, const char *dir, const char *name)
{
    int n = snprintf(out, cap, "%s/%s", dir, name);
    return n > 0 && (size_t)n < cap && (size_t)n < HAL_FS_PATH_MAX;
}

static const fent_t *chosen(void)
{
    int i = s_list.sel;
    return i >= 0 && i < s->n ? &s->f[i] : NULL;
}

static const char *chosen_path(void)
{
    const fent_t *e = chosen();
    if (!e || !join(s->path, sizeof(s->path), s_cwd, e->name)) {
        return NULL;
    }
    return s->path;
}

static bool name_ok(const char *n)
{
    if (!n[0] || !strcmp(n, ".") || !strcmp(n, "..") || strlen(n) >= HAL_FS_NAME_MAX) {
        return false;
    }
    for (; *n; n++) {
        if (strchr("/\\:*?\"<>|", *n) || (unsigned char)*n < ' ') {
            return false;
        }
    }
    return true;
}

static void problem(const char *title, const char *what, int rc)
{
    char msg[96];
    const char *why = rc == HAL_FS_ENOSPC   ? "The SD card is full."
                      : rc == HAL_FS_EEXIST ? "That name is already taken."
                      : rc == HAL_FS_ENOVOL ? "No SD card."
                                            : "The SD card couldn't complete the action.";
    snprintf(msg, sizeof(msg), "%s %s", what, why);
    ui_alert(UI_ALERT_ERROR, title, msg, "OK");
}

/* ---- Listing --------------------------------------------------------------------------- */

static int cmp(const void *a, const void *b)
{
    const fent_t *x = a, *y = b;
    if (x->dir != y->dir) {
        return x->dir ? -1 : 1;
    }
    if (s_sort == 1 && x->mtime != y->mtime) {
        return x->mtime > y->mtime ? -1 : 1;
    }
    if (s_sort == 2 && !x->dir && x->size != y->size) {
        return x->size > y->size ? -1 : 1;
    }
    return ui_str_collate(x->name, y->name);
}

static void set_crumbs(void)
{
    /* "Card", then each folder below it: the popup goes back to any of them. */
    const char *p = s_cwd + strlen(ROOT);
    s->ncrumbs = 0;
    snprintf(s->crumb_txt[s->ncrumbs++], HAL_FS_NAME_MAX, "%s", tr("Card"));
    while (*p == '/' && s->ncrumbs < CRUMBS) {
        p++;
        const char *e = strchr(p, '/');
        int len = e ? (int)(e - p) : (int)strlen(p);
        snprintf(s->crumb_txt[s->ncrumbs++], HAL_FS_NAME_MAX, "%.*s", len, p);
        p += len;
    }
    for (int i = 0; i < s->ncrumbs; i++) {
        s->crumbs[i] = s->crumb_txt[i];
    }
    s_crumb_list.items = s->crumbs;
    s_crumb_list.count = (int16_t)s->ncrumbs;
    s_crumb_list.sel = (int16_t)(s->ncrumbs - 1);
    ui_form_get(&s_form, ID_PATH)->text = s->crumbs[s->ncrumbs - 1];
}

static void set_status(void)
{
    if (s_clip[0]) {
        const char *b = strrchr(s_clip, '/');
        snprintf(s->status, sizeof(s->status), "%s %.18s", s_clip_cut ? tr("Move") : tr("Copy"),
                 b ? b + 1 : s_clip);
    } else {
        snprintf(s->status, sizeof(s->status), s->n == 1 ? tr("%d item") : tr("%d items"), s->n);
    }
    ui_form_get(&s_form, ID_STATUS)->text = s->status;
    ui_form_get(&s_form, ID_PASTE)->flags = s_clip[0] ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_form, ID_UP)->flags = strcmp(s_cwd, ROOT) ? 0 : UI_F_DISABLED;
}

static void load(const char *keep)
{
    s->n = 0;
    int dh = hal_fs_dir_open(s_cwd);
    if (dh < 0 && strcmp(s_cwd, ROOT)) { /* gone (deleted on a computer): the card's top */
        snprintf(s_cwd, sizeof(s_cwd), "%s", ROOT);
        dh = hal_fs_dir_open(s_cwd);
    }
    if (dh >= 0) {
        hal_fs_entry_t e;
        while (s->n < MAX_FILES && hal_fs_dir_read(dh, &e) == 1) {
            if (e.name[0] == '.' && !s_hidden) {
                continue;
            }
            fent_t *f = &s->f[s->n++];
            snprintf(f->name, sizeof(f->name), "%s", e.name);
            f->size = e.size;
            f->mtime = e.mtime;
            f->dir = e.is_dir;
        }
        hal_fs_dir_close(dh);
    }
    qsort(s->f, (size_t)s->n, sizeof(fent_t), cmp);
    s_list.sel = -1;
    for (int i = 0; i < s->n; i++) {
        s->names[i] = s->f[i].name;
        if (keep && !strcmp(s->f[i].name, keep)) {
            s_list.sel = (int16_t)i;
        }
    }
    s_list.items = s->names;
    s_list.count = (int16_t)s->n;
    if (s_list.top >= s->n) {
        s_list.top = 0;
    }
    set_crumbs();
    set_status();
}

static void show(const char *keep)
{
    load(keep);
    ui_form_draw(&s_form);
}

static void go(const char *dir)
{
    snprintf(s_cwd, sizeof(s_cwd), "%.*s", (int)sizeof(s_cwd) - 1, dir);
    s_list.top = 0;
    show(NULL);
}

static void up(void)
{
    char *b = strrchr(s_cwd, '/');
    if (!strcmp(s_cwd, ROOT) || !b) {
        return;
    }
    char was[HAL_FS_NAME_MAX];
    snprintf(was, sizeof(was), "%s", b + 1);
    *b = '\0';
    s_list.top = 0;
    show(was); /* the folder we came out of, chosen */
}

static void draw_row(int i, ui_rect_t r, bool sel)
{
    const fent_t *f = &s->f[i];
    ui_color_t bg = ui_role(sel ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    int y = r.y + (r.h - 9) / 2, x = r.x + 4;
    if (f->dir) { /* a folder: a tab and a body */
        ui_fb_rect(x, y + 2, 11, 7, fg);
        ui_fb_hline(x, y + 1, 5, fg);
        ui_fb_vline(x + 5, y + 1, 1, fg);
    } else { /* a page with a folded corner */
        ui_fb_rect(x + 2, y, 8, 9, fg);
        ui_fb_hline(x + 7, y + 2, 3, fg);
        ui_fb_vline(x + 7, y, 3, fg);
    }
    char right[16] = ">";
    if (!f->dir) {
        size_text(f->size, right, sizeof(right));
    }
    int rw = ui_text_width(&ui_font_small, right);
    int ty = r.y + (r.h - ui_font_std.height) / 2;
    ui_text_draw_trunc(&ui_font_std, x + 16, ty, f->name, r.w - 26 - rw - 6, fg);
    ui_text_draw(&ui_font_small, r.x + r.w - rw - 4, r.y + (r.h - ui_font_small.height) / 2,
                 right, fg);
}

/* ---- Opening --------------------------------------------------------------------------- */

static bool looks_text(const char *b, int n)
{
    for (int i = 0; i < n && i < 512; i++) {
        if (b[i] == 0) {
            return false;
        }
    }
    return true;
}

static void view_text(const char *path, const char *name, int n, uint32_t size)
{
    enum { V_TEXT = 1, V_DONE, V_NOTE };
    static ui_field_t fld;
    static char note[40];
    static ui_widget_t w[] = {
        {V_TEXT, UI_FIELD, 0, {4, 18, 232, 200}, NULL, NULL, 0, &fld, UI_A_FILL,
         UI_S_FIELD_VIEW},
        {V_DONE, UI_BUTTON, 0, {4, 222, 50, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
        {V_NOTE, UI_LABEL, UI_F_RIGHT, {60, 225, 176, 11}, note, &ui_font_small, 0, NULL,
         UI_A_BOTTOM | UI_A_WIDE},
    };
    (void)path;
    while (n > 0 && ((unsigned char)s->view[n - 1] & 0xC0) == 0x80) {
        n--; /* not in the middle of a character */
    }
    if (n > 0 && (unsigned char)s->view[n - 1] >= 0xC0) {
        n--;
    }
    s->view[n] = '\0';
    fld = (ui_field_t){0};
    fld.buf = s->view;
    fld.cap = (uint16_t)(VIEW_MAX + 1);
    fld.len = (uint16_t)n;
    fld.multiline = true;
    if ((uint32_t)n < size) {
        char sz[16];
        size_text((uint32_t)n, sz, sizeof(sz));
        snprintf(note, sizeof(note), "The first %s", sz);
    } else {
        note[0] = '\0';
    }
    ui_form_t f = {.title = name, .widgets = w, .count = 3};
    f.track = -1;
    ui_form_draw(&f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if ((e.type == EVT_CTL_SELECT && e.ctl.id == V_DONE) ||
            (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    ui_form_closed(&f);
    ui_form_draw(&s_form);
}

static void info(void);

static void open_chosen(void)
{
    const fent_t *e = chosen();
    const char *p = chosen_path();
    if (!e || !p) {
        return;
    }
    if (e->dir) {
        go(p);
        return;
    }
    /* A built-in app's own file, or one a card app opens (its manifest's "opens"; the user
     * chooses among several): os/open.h. */
    int rc = open_thing(p);
    if (rc >= 0) {
        return; /* opening, or the user cancelled */
    }
    int fd = hal_fs_open(p, HAL_FS_READ);
    int n = fd >= 0 ? hal_fs_read(fd, s->view, VIEW_MAX) : -1;
    if (fd >= 0) {
        hal_fs_close(fd);
    }
    if (n >= 0 && looks_text(s->view, n)) {
        view_text(p, e->name, n, e->size);
    } else {
        info();
    }
}

static void info(void)
{
    const fent_t *e = chosen();
    if (!e) {
        return;
    }
    char msg[320], when[48] = "unknown", what[40];
    if (e->mtime) {
        dt_t t;
        char d[24], hm[12];
        dt_from_secs(tz_local((int64_t)e->mtime), &t);
        dt_format_date_short(t.year, t.month, t.day, d, sizeof(d));
        dt_format_time(t.hour, t.min, hm, sizeof(hm));
        snprintf(when, sizeof(when), "%s %s", d, hm);
    }
    if (e->dir) {
        int count = 0;
        const char *p = chosen_path();
        int dh = p ? hal_fs_dir_open(p) : -1;
        hal_fs_entry_t x;
        while (dh >= 0 && hal_fs_dir_read(dh, &x) == 1) {
            count++;
        }
        if (dh >= 0) {
            hal_fs_dir_close(dh);
        }
        snprintf(what, sizeof(what), "Folder, %d item%s", count, count == 1 ? "" : "s");
    } else {
        char sz[16];
        size_text(e->size, sz, sizeof(sz));
        const char *dot = strrchr(e->name, '.');
        snprintf(what, sizeof(what), "%s%s file, %s", dot && dot[1] ? dot + 1 : "",
                 dot && dot[1] ? "" : "A", sz);
        if (dot && dot[1]) {
            for (char *c = what; *c && *c != ' '; c++) {
                *c = (char)((*c >= 'a' && *c <= 'z') ? *c - 32 : *c);
            }
        }
    }
    snprintf(msg, sizeof(msg), "%.60s\n%s\nChanged %s\nIn %s", e->name, what, when,
             strcmp(s_cwd, ROOT) ? s_cwd + strlen(ROOT) : "the card's top folder");
    ui_alert(UI_ALERT_INFO, "Info", msg, "OK");
}

/* ---- Changing ---------------------------------------------------------------------------- */

static void new_folder(void)
{
    char name[HAL_FS_NAME_MAX] = "New Folder";
    if (!ui_prompt("New Folder", "Name:", name, sizeof(name))) {
        return;
    }
    if (!name_ok(name) || !join(s->path, sizeof(s->path), s_cwd, name)) {
        ui_alert(UI_ALERT_ERROR, "New Folder", "That name isn't allowed.", "OK");
        return;
    }
    int rc = hal_fs_mkdir(s->path);
    if (rc < 0) {
        problem("New Folder", "", rc);
        return;
    }
    show(name);
}

static void rename_chosen(void)
{
    const fent_t *e = chosen();
    char from[HAL_FS_PATH_MAX + HAL_FS_NAME_MAX], to[HAL_FS_PATH_MAX + HAL_FS_NAME_MAX];
    char name[HAL_FS_NAME_MAX];
    if (!e || !join(from, sizeof(from), s_cwd, e->name)) {
        return;
    }
    snprintf(name, sizeof(name), "%s", e->name);
    if (!ui_prompt("Rename", "Name:", name, sizeof(name)) || !strcmp(name, e->name)) {
        return;
    }
    if (!name_ok(name) || !join(to, sizeof(to), s_cwd, name)) {
        ui_alert(UI_ALERT_ERROR, "Rename", "That name isn't allowed.", "OK");
        return;
    }
    hal_fs_entry_t st;
    /* a name differing only in capitals is the same file on the card */
    if (strcasecmp(name, e->name) && hal_fs_stat(to, &st) == 0) {
        problem("Rename", "", HAL_FS_EEXIST);
        return;
    }
    int rc = hal_fs_rename(from, to);
    if (rc < 0) {
        problem("Rename", "", rc);
        return;
    }
    if (!strcmp(s_clip, from)) {
        s_clip[0] = '\0';
    }
    show(name);
}

/* Removes a file, or a folder and everything in it. `path` (cap HAL_FS_PATH_MAX + name) is
 * changed while it works and put back. Never lists and removes at once (not safe on every
 * file system): takes the first entry, removes it, and lists again. */
static int remove_tree(char *path, int depth)
{
    hal_fs_entry_t st;
    int rc = hal_fs_stat(path, &st);
    if (rc < 0) {
        return rc;
    }
    if (!st.is_dir) {
        return hal_fs_remove(path);
    }
    if (depth > MAX_DEPTH) {
        return HAL_FS_EINVAL;
    }
    size_t len = strlen(path);
    for (;;) {
        int dh = hal_fs_dir_open(path);
        if (dh < 0) {
            return dh;
        }
        hal_fs_entry_t e;
        int got = hal_fs_dir_read(dh, &e);
        hal_fs_dir_close(dh);
        if (got != 1) {
            break;
        }
        if (len + 1 + strlen(e.name) >= HAL_FS_PATH_MAX) {
            return HAL_FS_EINVAL;
        }
        path[len] = '/';
        strcpy(path + len + 1, e.name);
        rc = remove_tree(path, depth + 1);
        path[len] = '\0';
        if (rc < 0) {
            return rc;
        }
    }
    return hal_fs_remove(path);
}

static void delete_chosen(void)
{
    const fent_t *e = chosen();
    const char *p = chosen_path();
    char msg[120];
    if (!e || !p) {
        return;
    }
    snprintf(msg, sizeof(msg), e->dir ? "Delete the folder \"%.40s\" and everything in it?"
                                      : "Delete \"%.50s\"?",
             e->name);
    if (ui_alert(UI_ALERT_CONFIRM, "Delete", msg, "Delete|Cancel") != 0) {
        return;
    }
    if (!strncmp(s_clip, p, strlen(p))) {
        s_clip[0] = '\0';
    }
    int rc = remove_tree(s->path, 0);
    if (rc < 0) {
        problem("Delete", "Some items weren't deleted.", rc);
    }
    show(NULL);
}

static int copy_file(const char *from, const char *to)
{
    int fd = hal_fs_open(from, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    fs_writer_t w;
    int rc = fs_writer_open(&w, to);
    if (rc < 0) {
        hal_fs_close(fd);
        return rc;
    }
    int n;
    while ((n = hal_fs_read(fd, s->copybuf, (int)sizeof(s->copybuf))) > 0) {
        fs_writer_put(&w, (const char *)s->copybuf, n);
    }
    hal_fs_close(fd);
    if (n < 0) {
        fs_writer_abort(&w);
        return n;
    }
    return fs_writer_commit(&w);
}

/* Copies a file or a folder tree. Lists each folder entry by entry (its k-th entry,
 * opened again each time), so only one folder is open at once. */
static int copy_tree(char *from, char *to, int depth)
{
    hal_fs_entry_t st;
    int rc = hal_fs_stat(from, &st);
    if (rc < 0) {
        return rc;
    }
    if (!st.is_dir) {
        return copy_file(from, to);
    }
    if (depth > MAX_DEPTH) {
        return HAL_FS_EINVAL;
    }
    rc = hal_fs_mkdir(to);
    if (rc < 0 && rc != HAL_FS_EEXIST) {
        return rc;
    }
    size_t fl = strlen(from), tl = strlen(to);
    for (int k = 0;; k++) {
        int dh = hal_fs_dir_open(from);
        if (dh < 0) {
            return dh;
        }
        hal_fs_entry_t e;
        int got = 0;
        for (int i = 0; i <= k && (got = hal_fs_dir_read(dh, &e)) == 1; i++) {
        }
        hal_fs_dir_close(dh);
        if (got != 1) {
            return 0;
        }
        size_t el = strlen(e.name);
        if (fl + 1 + el >= HAL_FS_PATH_MAX || tl + 1 + el >= HAL_FS_PATH_MAX) {
            return HAL_FS_EINVAL;
        }
        from[fl] = '/';
        strcpy(from + fl + 1, e.name);
        to[tl] = '/';
        strcpy(to + tl + 1, e.name);
        rc = copy_tree(from, to, depth + 1);
        from[fl] = '\0';
        to[tl] = '\0';
        if (rc < 0) {
            return rc;
        }
    }
}

/* A free name for `name` in the current folder: itself, else "name copy", "name copy 2"... */
static bool free_name(const char *name, char *out, int cap)
{
    const char *dot = strrchr(name, '.');
    int stem = dot && dot != name ? (int)(dot - name) : (int)strlen(name);
    hal_fs_entry_t st;
    for (int i = 0; i < 100; i++) {
        if (i == 0) {
            snprintf(out, (size_t)cap, "%s", name);
        } else if (i == 1) {
            snprintf(out, (size_t)cap, "%.*s copy%s", stem, name, name + stem);
        } else {
            snprintf(out, (size_t)cap, "%.*s copy %d%s", stem, name, i, name + stem);
        }
        char p[HAL_FS_PATH_MAX + HAL_FS_NAME_MAX];
        if (!join(p, sizeof(p), s_cwd, out)) {
            return false;
        }
        if (hal_fs_stat(p, &st) != 0) {
            return true;
        }
    }
    return false;
}

static void paste(void)
{
    char from[HAL_FS_PATH_MAX + HAL_FS_NAME_MAX], to[HAL_FS_PATH_MAX + HAL_FS_NAME_MAX];
    char name[HAL_FS_NAME_MAX];
    hal_fs_entry_t st;
    if (!s_clip[0]) {
        return;
    }
    const char *title = s_clip_cut ? "Move" : "Copy";
    if (hal_fs_stat(s_clip, &st) != 0) {
        ui_alert(UI_ALERT_ERROR, title, "It no longer exists.", "OK");
        s_clip[0] = '\0';
        show(NULL);
        return;
    }
    size_t cl = strlen(s_clip);
    if (st.is_dir && !strncmp(s_cwd, s_clip, cl) && (s_cwd[cl] == '\0' || s_cwd[cl] == '/')) {
        ui_alert(UI_ALERT_ERROR, title, "Can't move a folder into itself.", "OK");
        return;
    }
    const char *b = strrchr(s_clip, '/');
    char *slash = strrchr(s_clip, '/');
    bool same_place = slash && (size_t)(slash - s_clip) == strlen(s_cwd) &&
                      !strncmp(s_clip, s_cwd, strlen(s_cwd));
    if (s_clip_cut && same_place) {
        s_clip[0] = '\0'; /* moved to where it is: nothing to do */
        show(b + 1);
        return;
    }
    if (!free_name(b + 1, name, sizeof(name)) || !join(to, sizeof(to), s_cwd, name)) {
        problem(title, "", HAL_FS_EINVAL);
        return;
    }
    snprintf(from, sizeof(from), "%s", s_clip);
    int rc;
    if (s_clip_cut) {
        rc = hal_fs_rename(from, to);
    } else {
        snprintf(s->status, sizeof(s->status), "%s", tr("Copying..."));
        ui_form_draw_widget(&s_form, ID_STATUS);
        ui_fb_flush();
        rc = copy_tree(from, to, 0);
    }
    if (rc < 0) {
        problem(title, s_clip_cut ? "Couldn't move it." : "Some items weren't copied.", rc);
    } else if (s_clip_cut) {
        s_clip[0] = '\0'; /* a cut is pasted once; a copy may be pasted again */
    }
    show(name);
}

static void clip(bool cut)
{
    const char *p = chosen_path();
    if (!p) {
        return;
    }
    snprintf(s_clip, sizeof(s_clip), "%.*s", (int)sizeof(s_clip) - 1, p);
    s_clip_cut = cut;
    set_status();
    ui_form_draw(&s_form);
}

static void row_menu(void)
{
    static const char *const items[] = {"Open", "Rename...", "Copy", "Cut", "Delete...", "Info"};
    static const int cmds[] = {CMD_OPEN, CMD_RENAME, CMD_COPY, CMD_CUT, CMD_DELETE, CMD_INFO};
    int k = ui_row_menu(items, 6);
    if (k >= 0) {
        evt_t e = {.type = EVT_MENU};
        e.ctl.id = (uint16_t)cmds[k];
        evt_post(&e);
    }
}

static void command(int id)
{
    if (id >= CMD_OPEN && id <= CMD_INFO && !chosen()) {
        ui_alert(UI_ALERT_INFO, "Files", "Choose a file or folder first.", "OK");
        return;
    }
    switch (id) {
    case CMD_OPEN:
        open_chosen();
        break;
    case CMD_RENAME:
        rename_chosen();
        break;
    case CMD_COPY:
    case CMD_CUT:
        clip(id == CMD_CUT);
        break;
    case CMD_DELETE:
        delete_chosen();
        break;
    case CMD_INFO:
        info();
        break;
    case CMD_NEWDIR:
        new_folder();
        break;
    case CMD_PASTE:
        paste();
        break;
    case CMD_BY_NAME:
    case CMD_BY_DATE:
    case CMD_BY_SIZE:
        s_sort = id - CMD_BY_NAME;
        show(chosen() ? chosen()->name : NULL);
        break;
    case CMD_HIDDEN:
        s_hidden = !s_hidden;
        s_opt_items[4].label = s_hidden ? "Hide Hidden Files" : "Show Hidden Files";
        show(NULL);
        break;
    }
}

/* ---- App ------------------------------------------------------------------------------- */

static void files_start(void)
{
    late_settle(NULL); /* the files as they are */
    s = os_app_alloc(sizeof(*s));
    if (s) {
        memset(s, 0, sizeof(*s));
        s->f = os_app_alloc_raw(sizeof(fent_t) * MAX_FILES);
        s->names = os_app_alloc(sizeof(char *) * MAX_FILES);
        s->view = os_app_alloc(VIEW_MAX + 1);
    }
    if (!s || !s->f || !s->names || !s->view) {
        ui_alert(UI_ALERT_ERROR, "Files", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    show(NULL);
}

static void files_stop(void)
{
    s = NULL;
}

static void files_handle(const evt_t *e)
{
    if (!s) {
        return;
    }
    if (e->type == EVT_REDRAW) {
        show(chosen() ? chosen()->name : NULL);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_LST_SELECT:
        if (e->ctl.id == ID_LIST) {
            open_chosen();
        }
        break;
    case EVT_ROW_HOLD:
        if (e->ctl.id == ID_LIST && e->ctl.value >= 0 && e->ctl.value < s->n) {
            s_list.sel = (int16_t)e->ctl.value;
            ui_form_draw_widget(&s_form, ID_LIST);
            row_menu();
        }
        break;
    case EVT_POPUP_SELECT:
        if (e->ctl.id == ID_PATH && e->ctl.value >= 0 && e->ctl.value < s->ncrumbs - 1) {
            char dir[HAL_FS_PATH_MAX];
            snprintf(dir, sizeof(dir), "%s", ROOT);
            for (int i = 1; i <= e->ctl.value; i++) {
                size_t n = strlen(dir);
                snprintf(dir + n, sizeof(dir) - n, "/%s", s->crumb_txt[i]);
            }
            go(dir);
        } else {
            ui_form_draw(&s_form);
        }
        break;
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_UP) {
            up();
        } else if (e->ctl.id == ID_NEW) {
            new_folder();
        } else if (e->ctl.id == ID_PASTE) {
            paste();
        }
        break;
    case EVT_MENU:
        command(e->ctl.id);
        break;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_UP || e->key.code == KEY_DOWN) {
            int sel = s_list.sel + (e->key.code == KEY_UP ? -1 : 1);
            if (sel >= 0 && sel < s->n) {
                s_list.sel = (int16_t)sel;
                ui_form_draw_widget(&s_form, ID_LIST);
            }
        }
        break;
    default:
        break;
    }
}

const os_app_t files_app = {
    .name = "files",
    .title = "Files",
    .start = files_start,
    .handle = files_handle,
    .stop = files_stop,
    .draw_icon = icon_files,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_UTILITIES,
};
