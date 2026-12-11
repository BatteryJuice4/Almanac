/*
 * store_app.c — the Store (docs/store.md): apps from the sources the user trusts.
 *
 * The list shows every source's apps (each source's index checked against its pinned
 * key; the last good copy is kept in PDA/.cache/store/ so the list shows without Wi-Fi):
 * a row's name and version, its summary, and Installed / Update. Refresh fetches the
 * indexes again; Updates shows only apps with a newer version from their own source.
 * A tap opens the app's page (its description, fetched and checked against the index),
 * with Install / Update, Remove and Back. Sources lists the sources: Add... asks for an
 * address, fetches its key.pub and shows the key's fingerprint before trusting it.
 *
 * Downloads go a step at a time between events (os/store.h), with a progress box whose
 * Cancel stops them. A package is written to PDA/.cache/store/download.pda, its SHA-256
 * and size compared with the signed index, then installed (os/pkgzip.h).
 */
#include "apps/store/store_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "hal.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/pkg.h"
#include "os/pkgzip.h"
#include "os/store.h"
#include "os/store_idx.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/rich.h"
#include "ui/theme.h"

#define TAG "storeapp"

#define INDEX_CAP (256 * 1024)
#define PAGE_CAP  (16 * 1024)
#define APPS_CAP  400
#define DOWNLOAD  STORE_CACHE_DIR "/download.pda"
#define PKG_LIMIT (8 * 1024 * 1024)

enum { ID_TABLE = 1, ID_SCROLL, ID_REFRESH, ID_UPDATES, ID_SOURCES, ID_STATUS };
enum { ID_VIEW = 1, ID_INSTALL, ID_REMOVE, ID_BACK };
enum { ID_SRC_TABLE = 1, ID_SRC_SCROLL, ID_ADD, ID_DELETE, ID_DONE };

typedef enum { SCREEN_LIST, SCREEN_APP, SCREEN_SOURCES } screen_t;

/* What the download under way is for. */
typedef enum {
    JOB_NONE,
    JOB_INDEX, /* a source's index.json */
    JOB_SIG,   /* then its index.sig */
    JOB_PAGE,  /* an app's page */
    JOB_PKG,   /* an app's package */
    JOB_KEY,   /* a new source's key.pub */
} job_t;

typedef struct {
    store_source_t sources[STORE_SOURCES_MAX];
    int nsources;
    store_app_t *apps; /* every source's, in order */
    uint8_t *src_of;
    int napps;
    int *rows; /* the apps shown (all, or the updates) */
    int nrows;
    bool updates_only;
    char *buf; /* index and key downloads */
    char *page;
    char *view; /* the app page's markup */
    store_get_t get;
    job_t job;
    int job_src; /* the source being refreshed */
    int job_app; /* the app being installed or shown */
    int bad_sources;
    char new_url[STORE_URL_MAX];
    char status[48];
    screen_t screen;
    int shown;   /* the app on the page */
    int desc_of; /* the app `desc` belongs to, -1: none */
    char desc[4096];
    void *work; /* lent to os/store.c */
} state_t;

static state_t *S;

/* ---- Forms ---- */

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void src_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);

static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, 30, s_cols, cell, NULL, ID_SCROLL};
static ui_scroll_t s_scroll;
static ui_widget_t s_w[] = {
    {ID_TABLE, UI_TABLE, 0, {0, 18, 228, 198}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_SCROLL, UI_SCROLL, 0, {230, 18, 10, 198}, NULL, NULL, 0, &s_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_REFRESH, UI_BUTTON, 0, {2, 222, 52, 16}, "Refresh", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_UPDATES, UI_PUSH, 0, {58, 222, 52, 16}, "Updates", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SOURCES, UI_BUTTON, 0, {114, 222, 52, 16}, "Sources", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_STATUS,
     UI_LABEL,
     0,
     {170, 224, 68, 12},
     "",
     &ui_font_small,
     0,
     NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
};

enum { CMD_REFRESH = 1, CMD_SOURCES };
static const ui_menu_item_t s_items[] = {{CMD_REFRESH, "Refresh", 'R'},
                                         {CMD_SOURCES, "Sources...", 'S'}};
static const ui_menu_t s_menus[] = {{"Store", s_items, 2}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static void list_draw(ui_form_t *f);
static ui_form_t s_form = {
    .title = "Store", .widgets = s_w, .count = 6, .menu = &s_menubar, .draw = list_draw};

static ui_rich_t s_rich;
static ui_widget_t s_app_w[] = {
    {ID_VIEW, UI_RICH, 0, {0, 18, 240, 198}, NULL, NULL, 0, &s_rich, UI_A_WIDE | UI_A_TALL},
    {ID_INSTALL, UI_BUTTON, 0, {2, 222, 52, 16}, "Install", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_REMOVE, UI_BUTTON, 0, {58, 222, 52, 16}, "Remove", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_BACK, UI_BUTTON, 0, {114, 222, 40, 16}, "Back", NULL, 0, NULL, UI_A_BOTTOM},
};
static char s_app_title[40];
static ui_form_t s_app_form = {.title = s_app_title, .widgets = s_app_w, .count = 4};

static ui_table_t s_src_table = {0, 1, 0, -1, 30, s_cols, src_cell, NULL, ID_SRC_SCROLL};
static ui_scroll_t s_src_scroll;
static ui_widget_t s_src_w[] = {
    {ID_SRC_TABLE,
     UI_TABLE,
     0,
     {0, 18, 228, 198},
     NULL,
     NULL,
     0,
     &s_src_table,
     UI_A_WIDE | UI_A_TALL},
    {ID_SRC_SCROLL,
     UI_SCROLL,
     0,
     {230, 18, 10, 198},
     NULL,
     NULL,
     0,
     &s_src_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_ADD, UI_BUTTON, 0, {2, 222, 44, 16}, "Add...", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DELETE, UI_BUTTON, 0, {50, 222, 52, 16}, "Remove", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DONE, UI_BUTTON, 0, {106, 222, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};
static void src_draw(ui_form_t *f);
static ui_form_t s_src_form = {
    .title = "Sources", .widgets = s_src_w, .count = 5, .draw = src_draw};

/* ---- The apps ---- */

static void cache_path(int src, const char *ext, char *out, int cap)
{
    /* a short name from the URL's hash: one pair of files a source */
    uint8_t h[32];
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, S->sources[src].url, strlen(S->sources[src].url));
    sha256_final(&s, h);
    snprintf(out, (size_t)cap, "%s/%02x%02x%02x%02x.%s", STORE_CACHE_DIR, h[0], h[1], h[2], h[3],
             ext);
}

/* The installed app's version, or NULL. */
static const char *installed(const char *id)
{
    const pkg_t *p = pkg_find(id);
    return p ? (p->info.version[0] ? p->info.version : "?") : NULL;
}

/* An update: installed from this source, and the source's is newer. */
static bool is_update(int i)
{
    const store_app_t *a = &S->apps[i];
    const char *v = installed(a->id);
    char from[STORE_URL_MAX];
    return v && !a->too_new && store_origin(a->id, from, sizeof(from)) &&
           !strcmp(from, S->sources[S->src_of[i]].url) && store_version_cmp(a->version, v) > 0;
}

static void make_rows(void)
{
    S->nrows = 0;
    for (int i = 0; i < S->napps; i++) {
        if (!S->updates_only || is_update(i)) {
            S->rows[S->nrows++] = i;
        }
    }
    s_table.rows = (int16_t)S->nrows;
    s_table.sel = -1;
    if (s_table.top > S->nrows) {
        s_table.top = 0;
    }
}

/* Reads every source's cached, signed index into the list. */
static void load_indexes(void)
{
    S->napps = 0;
    S->bad_sources = 0;
    for (int s = 0; s < S->nsources; s++) {
        char ip[HAL_FS_PATH_MAX], sp[HAL_FS_PATH_MAX];
        cache_path(s, "json", ip, sizeof(ip));
        cache_path(s, "sig", sp, sizeof(sp));
        char sig[STORE_SIG_BYTES + 1]; /* fs_read_file adds a NUL */
        int n = fs_read_file(ip, S->buf, INDEX_CAP);
        if (n <= 0) {
            continue; /* not fetched yet */
        }
        if (fs_read_file(sp, sig, sizeof(sig)) != STORE_SIG_BYTES ||
            !store_idx_signed(S->buf, (size_t)n, (const uint8_t *)sig, S->sources[s].key)) {
            S->bad_sources++;
            LOG_W(TAG, "%s: the saved list isn't signed by its key", S->sources[s].url);
            continue;
        }
        store_idx_t idx;
        if (!store_idx_parse(S->buf, (size_t)n, &idx, S->apps + S->napps, APPS_CAP - S->napps)) {
            S->bad_sources++;
            LOG_W(TAG, "%s: not a store list", S->sources[s].url);
            continue;
        }
        for (int i = 0; i < idx.count; i++) {
            S->src_of[S->napps + i] = (uint8_t)s;
        }
        S->napps += idx.count;
    }
    make_rows();
}

static void set_status(const char *t)
{
    snprintf(S->status, sizeof(S->status), "%s", t);
    ui_form_get(&s_form, ID_STATUS)->text = S->status;
    if (S->screen == SCREEN_LIST) {
        ui_form_draw_widget(&s_form, ID_STATUS);
    }
}

static void count_status(void)
{
    char t[48];
    if (!S->nsources) {
        set_status("");
        return;
    }
    int ups = 0;
    for (int i = 0; i < S->napps; i++) {
        ups += is_update(i);
    }
    if (ups) {
        snprintf(t, sizeof(t), "%d app%s, %d new", S->napps, S->napps == 1 ? "" : "s", ups);
    } else {
        snprintf(t, sizeof(t), "%d app%s", S->napps, S->napps == 1 ? "" : "s");
    }
    set_status(t);
}

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    if (row >= S->nrows) {
        return;
    }
    int i = S->rows[row];
    const store_app_t *a = &S->apps[i];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const char *v = installed(a->id);
    char right[32];
    if (a->too_new) {
        snprintf(right, sizeof(right), "needs update");
    } else if (is_update(i)) {
        snprintf(right, sizeof(right), "Update %s", a->version);
    } else if (v) {
        snprintf(right, sizeof(right), "Installed");
    } else {
        snprintf(right, sizeof(right), "%s", a->version);
    }
    const ui_font_t *sf = &ui_font_small;
    int rw = ui_text_width(sf, right);
    ui_text_draw(sf, r.x + r.w - 2 - rw, r.y + 3, right, fg);
    ui_text_draw_trunc(&ui_font_bold, r.x + 3, r.y + 1, a->name, r.w - rw - 10, fg);
    ui_text_draw_trunc(&ui_font_std, r.x + 3, r.y + 15, a->summary[0] ? a->summary : a->author,
                       r.w - 6, fg);
    if (!sel) {
        ui_draw_dotted_hline(r.x, r.y + r.h - 1, r.w, ui_role(UI_ROLE_TEXT));
    }
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    const char *l1 = NULL, *l2 = NULL;
    if (!S->nsources) {
        l1 = "No sources yet.";
        l2 = "Tap Sources to add one.";
    } else if (!S->nrows) {
        l1 = S->updates_only && S->napps ? "Every app is up to date." : "No apps yet.";
        l2 = S->updates_only && S->napps ? NULL : "Tap Refresh to look.";
    }
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    if (l1) {
        ui_draw_text_centered(
            &ui_font_std, ui_anchor_rect(ui_rect(0, 92, 240, 16), UI_A_WIDE | UI_A_VCENTER), l1, c);
    }
    if (l2) {
        ui_draw_text_centered(&ui_font_std,
                              ui_anchor_rect(ui_rect(0, 110, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              l2, c);
    }
}

static void show_list(void)
{
    S->screen = SCREEN_LIST;
    s_form.track = -1;
    ui_widget_t *u = ui_form_get(&s_form, ID_UPDATES);
    u->flags = S->updates_only ? (u->flags | UI_F_ON) : (u->flags & ~UI_F_ON);
    ui_form_get(&s_form, ID_STATUS)->text = S->status;
    ui_form_draw(&s_form);
    ui_form_sync_scrollbars(&s_form);
}

/* ---- Downloads ---- */

static void job_done(void);

static bool start(job_t job, const char *url, char *buf, int cap, const char *path, int32_t limit,
                  const char *what)
{
    S->job = job;
    /* the box first: opening it looks at the waiting events, which mustn't be the
     * download's */
    ui_progress_open("Store", what);
    if (!store_get(&S->get, url, buf, cap, path, limit)) {
        S->job = JOB_NONE;
        ui_progress_close();
        ui_alert(UI_ALERT_ERROR, "Store", S->get.error, "OK");
        return false;
    }
    os_set_timeout(100);
    return true;
}

static void stop_job(void)
{
    store_get_cancel(&S->get);
    S->job = JOB_NONE;
    ui_progress_close();
    os_set_timeout(-1);
}

/* The next source's index, or the end of a refresh. */
static void refresh_from(int s)
{
    for (; s < S->nsources; s++) {
        char url[STORE_URL_MAX + 16], what[64];
        snprintf(url, sizeof(url), "%sindex.json", S->sources[s].url);
        snprintf(what, sizeof(what), "Asking %.40s...", S->sources[s].name);
        S->job_src = s;
        if (S->job == JOB_NONE
                ? start(JOB_INDEX, url, S->buf, INDEX_CAP, NULL, INDEX_CAP - 1, what)
                : (ui_progress_draw(s * 100 / S->nsources, what), S->job = JOB_INDEX,
                   store_get(&S->get, url, S->buf, INDEX_CAP, NULL, INDEX_CAP - 1))) {
            return;
        }
        LOG_W(TAG, "%s: %s", S->sources[s].url, S->get.error);
        S->bad_sources++;
        if (S->get.error[0] && strstr(S->get.error, "Wi-Fi")) {
            break; /* no use trying the others */
        }
    }
    int failed = S->bad_sources; /* load_indexes counts afresh */
    stop_job();
    load_indexes();
    count_status();
    show_list();
    if (failed || S->bad_sources) {
        ui_alert(
            UI_ALERT_WARNING, "Store",
            S->nsources == 1
                ? "The source couldn't be read, or its list wasn't signed by its key."
                : "Some sources couldn't be read, or their lists weren't signed by their keys.",
            "OK");
    }
}

static void refresh(void)
{
    if (!S->nsources) {
        ui_alert(UI_ALERT_INFO, "Store", "Add a source first: tap Sources.", "OK");
        return;
    }
    S->bad_sources = 0;
    S->job = JOB_NONE;
    refresh_from(0);
}

/* index.json arrived: now its signature, into the end of the same buffer. */
static void got_index(void)
{
    int n = store_get_bytes(&S->get);
    char sig_url[STORE_URL_MAX + 16];
    snprintf(sig_url, sizeof(sig_url), "%sindex.sig", S->sources[S->job_src].url);
    char ip[HAL_FS_PATH_MAX];
    cache_path(S->job_src, "new", ip, sizeof(ip));
    fs_mkdirs(STORE_CACHE_DIR);
    if (fs_write_file(ip, S->buf, n) < 0) {
        S->bad_sources++;
        S->job = JOB_SIG;
        refresh_from(S->job_src + 1);
        return;
    }
    S->job = JOB_SIG;
    if (!store_get(&S->get, sig_url, S->buf, 256, NULL, STORE_SIG_BYTES)) {
        S->bad_sources++;
        refresh_from(S->job_src + 1);
    }
}

/* index.sig arrived: keep the pair if the source's key signed it. */
static void got_sig(void)
{
    int s = S->job_src;
    uint8_t sig[STORE_SIG_BYTES];
    bool ok = store_get_bytes(&S->get) == STORE_SIG_BYTES;
    memcpy(sig, S->buf, sizeof(sig));
    char np[HAL_FS_PATH_MAX], ip[HAL_FS_PATH_MAX], sp[HAL_FS_PATH_MAX];
    cache_path(s, "new", np, sizeof(np));
    cache_path(s, "json", ip, sizeof(ip));
    cache_path(s, "sig", sp, sizeof(sp));
    int n = ok ? fs_read_file(np, S->buf, INDEX_CAP) : -1;
    if (n > 0 && store_idx_signed(S->buf, (size_t)n, sig, S->sources[s].key)) {
        hal_fs_remove(ip);
        hal_fs_rename(np, ip);
        fs_write_file(sp, (const char *)sig, STORE_SIG_BYTES);
    } else {
        LOG_W(TAG, "%s: the index isn't signed by its key", S->sources[s].url);
        hal_fs_remove(np);
        S->bad_sources++;
    }
    refresh_from(s + 1);
}

/* ---- An app's page ---- */

static void append(char **o, char *end, const char *t)
{
    while (*t && *o < end - 1) {
        *(*o)++ = *t++;
    }
    **o = '\0';
}

/* Text for the markup, with the characters it uses written as they are. */
static void append_escaped(char **o, char *end, const char *t)
{
    for (; *t && *o < end - 2; t++) {
        if (strchr("\\*[]{}#>:-", *t)) {
            *(*o)++ = '\\';
        }
        *(*o)++ = *t;
    }
    **o = '\0';
}

/* An app's description is Markdown (the website shows it too); only the text view's
 * spans are taken as text, so a description can't look like the Store's own warnings. */
static void append_markdown(char **o, char *end, const char *t)
{
    for (; *t && *o < end - 2; t++) {
        if (*t == '{' || *t == '}') {
            *(*o)++ = '\\';
        }
        *(*o)++ = *t;
    }
    **o = '\0';
}

static void size_text(uint32_t b, char *out, int cap)
{
    if (b < 1024) {
        snprintf(out, (size_t)cap, "%u bytes", (unsigned)b);
    } else if (b < 1024 * 1024) {
        snprintf(out, (size_t)cap, "%u KB", (unsigned)((b + 1023) / 1024));
    } else {
        snprintf(out, (size_t)cap, "%u.%u MB", (unsigned)(b >> 20),
                 (unsigned)(((b & 0xFFFFF) * 10) >> 20));
    }
}

/* The "description" from a fetched page (JSON); "" if none. */
static void page_description(const char *page, int n, char *out, int cap)
{
    out[0] = '\0';
    json_t j;
    json_init(&j, page, (size_t)n);
    char key[16];
    if (!json_obj_begin(&j)) {
        return;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "description")) {
            json_get_str(&j, out, (size_t)cap);
        } else {
            json_skip(&j);
        }
    }
}

/* description: the page's, or NULL for the one fetched last for this app. */
static void show_app(int i, const char *description)
{
    if (!description && S->desc_of == i) {
        description = S->desc;
    }
    S->screen = SCREEN_APP;
    S->shown = i;
    const store_app_t *a = &S->apps[i];
    snprintf(s_app_title, sizeof(s_app_title), "%s", a->name);
    char *o = S->view, *end = S->view + PAGE_CAP;
    char line[160], size[24];
    S->view[0] = '\0';
    if (a->summary[0]) {
        append(&o, end, "**");
        append_escaped(&o, end, a->summary);
        append(&o, end, "**\n\n");
    }
    if (description && description[0]) {
        append_markdown(&o, end, description);
        append(&o, end, "\n\n");
    }
    size_text(a->size, size, sizeof(size));
    const char *v = installed(a->id);
    if (v && strcmp(v, a->version) != 0) {
        snprintf(line, sizeof(line), "Version %s (installed: %s), %s", a->version, v, size);
    } else {
        snprintf(line, sizeof(line), "Version %s%s, %s", a->version, v ? ", installed" : "", size);
    }
    append_escaped(&o, end, line);
    append(&o, end, "\\\n");
    if (a->author[0]) {
        snprintf(line, sizeof(line), "By %s", a->author);
        append_escaped(&o, end, line);
        append(&o, end, "\\\n");
    }
    snprintf(line, sizeof(line), "From %s", S->sources[S->src_of[i]].name);
    append_escaped(&o, end, line);
    append(&o, end, "\n\n");
    if (a->needs) {
        append(&o, end, "It asks to use: ");
        append(&o, end, a->needs & STORE_NEEDS_NET ? "the network" : "");
        append(&o, end, (a->needs & STORE_NEEDS_NET) && (a->needs & ~STORE_NEEDS_NET) ? ", " : "");
        append(&o, end, a->needs & STORE_NEEDS_RECORDS ? "your records" : "");
        append(&o, end,
               (a->needs & STORE_NEEDS_RECORDS) && (a->needs & STORE_NEEDS_TRACKS) ? ", " : "");
        append(&o, end, a->needs & STORE_NEEDS_TRACKS ? "your GPS tracks" : "");
        append(&o, end, ". It asks you first.\n\n");
    }
    if (a->too_new) {
        append(&o, end, "{r|It needs a newer system than this one.}\n");
    }
    s_rich =
        (ui_rich_t){.text = S->view, .len = (uint16_t)strlen(S->view), .height = -1, .bar = -1};
    ui_widget_t *inst = ui_form_get(&s_app_form, ID_INSTALL);
    inst->text = is_update(i) ? "Update" : v ? "Open" : "Install";
    inst->flags = a->too_new && !v ? UI_F_HIDDEN : 0;
    ui_form_get(&s_app_form, ID_REMOVE)->flags = v ? 0 : UI_F_HIDDEN;
    s_app_form.track = -1;
    ui_form_draw(&s_app_form);
}

static void open_app(int i)
{
    const store_app_t *a = &S->apps[i];
    S->job_app = i;
    if (!a->has_page) {
        show_app(i, NULL);
        return;
    }
    char url[STORE_URL_MAX + 48];
    snprintf(url, sizeof(url), "%sapps/%s.json", S->sources[S->src_of[i]].url, a->id);
    if (!start(JOB_PAGE, url, S->page, PAGE_CAP, NULL, PAGE_CAP - 1, "Getting its page...")) {
        show_app(i, NULL);
    }
}

static void got_page(void)
{
    const store_app_t *a = &S->apps[S->job_app];
    int n = store_get_bytes(&S->get);
    uint8_t h[32];
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, S->page, (size_t)n);
    sha256_final(&s, h);
    S->desc[0] = '\0';
    S->desc_of = S->job_app;
    if (!memcmp(h, a->page_sha256, 32)) {
        page_description(S->page, n, S->desc, sizeof(S->desc));
    } else {
        LOG_W(TAG, "%s: its page isn't the one the index lists", a->id);
    }
    stop_job();
    show_app(S->job_app, S->desc);
}

/* ---- Installing ---- */

static void install(int i)
{
    const store_app_t *a = &S->apps[i];
    const char *v = installed(a->id);
    char q[200], size[24], from[STORE_URL_MAX];
    size_text(a->size, size, sizeof(size));
    bool other = v && (!store_origin(a->id, from, sizeof(from)) ||
                       strcmp(from, S->sources[S->src_of[i]].url) != 0);
    if (v) {
        snprintf(q, sizeof(q), "%s %s with %s from %.30s (%s)? Its data is kept.%s",
                 is_update(i) ? "Update" : "Replace", v, a->version, S->sources[S->src_of[i]].name,
                 size, other ? " It came from somewhere else." : "");
    } else {
        snprintf(q, sizeof(q), "Install %.30s %s from %.30s (%s)?", a->name, a->version,
                 S->sources[S->src_of[i]].name, size);
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Store", q, "OK|Cancel") != 0) {
        return;
    }
    char url[STORE_URL_MAX + 64];
    snprintf(url, sizeof(url), "%spkg/%s.%s.pda", S->sources[S->src_of[i]].url, a->id, a->version);
    fs_mkdirs(STORE_CACHE_DIR);
    S->job_app = i;
    start(JOB_PKG, url, NULL, 0, DOWNLOAD, (int32_t)(a->size < PKG_LIMIT ? a->size : PKG_LIMIT),
          "Downloading...");
}

static void got_package(void)
{
    const store_app_t *a = &S->apps[S->job_app];
    bool ok =
        (uint32_t)store_get_bytes(&S->get) == a->size && !memcmp(S->get.digest, a->sha256, 32);
    ui_progress_draw(100, "Installing...");
    ui_fb_flush();
    int rc = PKGZIP_EFORMAT;
    if (ok) {
        size_t mark = os_app_heap_mark();
        void *work = os_app_alloc(PKGZIP_WORK_SIZE);
        rc = work ? pkgzip_install(DOWNLOAD, a->id, work, PKGZIP_WORK_SIZE) : PKGZIP_EMEMORY;
        os_app_heap_release(mark);
    }
    hal_fs_remove(DOWNLOAD);
    stop_job();
    if (!ok) {
        ui_alert(
            UI_ALERT_ERROR, "Store",
            "The download isn't the package the source's signed list names. Nothing was installed.",
            "OK");
    } else if (rc != PKGZIP_OK) {
        char m[120];
        snprintf(m, sizeof(m), "Not installed: %s.", pkgzip_error(rc));
        ui_alert(UI_ALERT_ERROR, "Store", m, "OK");
    } else {
        store_set_origin(a->id, S->sources[S->src_of[S->job_app]].url);
        LOG_I(TAG, "installed %s %s", a->id, a->version);
    }
    show_app(S->job_app, NULL);
}

static void remove_app(int i)
{
    const store_app_t *a = &S->apps[i];
    char q[160];
    snprintf(q, sizeof(q), "Remove %.30s and its data?", a->name);
    if (ui_alert(UI_ALERT_WARNING, "Store", q, "Remove|Cancel") != 0) {
        return;
    }
    if (pkg_remove(a->id) < 0) {
        ui_alert(UI_ALERT_ERROR, "Store", "It couldn't be removed from the card.", "OK");
    } else {
        store_set_origin(a->id, NULL);
    }
    show_app(i, NULL);
}

/* ---- Sources ---- */

static void src_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    if (row >= S->nsources) {
        return;
    }
    const store_source_t *s = &S->sources[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    char fp[40];
    store_fingerprint(s->key, fp);
    ui_text_draw_trunc(&ui_font_bold, r.x + 3, r.y + 1, s->name[0] ? s->name : s->url, r.w - 6, fg);
    ui_text_draw_trunc(&ui_font_small, r.x + 3, r.y + 16, fp, r.w - 6, fg);
    if (!sel) {
        ui_draw_dotted_hline(r.x, r.y + r.h - 1, r.w, ui_role(UI_ROLE_TEXT));
    }
}

static void src_draw(ui_form_t *f)
{
    (void)f;
    if (!S->nsources) {
        ui_draw_text_centered(&ui_font_std,
                              ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              "No sources: tap Add...", ui_role(UI_ROLE_TEXT));
    }
}

static void show_sources(void)
{
    S->screen = SCREEN_SOURCES;
    S->nsources = store_sources(S->sources, STORE_SOURCES_MAX);
    s_src_table.rows = (int16_t)S->nsources;
    s_src_table.sel = -1;
    s_src_form.track = -1;
    ui_form_draw(&s_src_form);
    ui_form_sync_scrollbars(&s_src_form);
}

static void add_source(void)
{
    char typed[STORE_URL_MAX] = "";
    if (!ui_prompt("Add a Source", "Address:", typed, sizeof(typed))) {
        show_sources();
        return;
    }
    if (!store_source_url(typed, S->new_url, sizeof(S->new_url))) {
        ui_alert(UI_ALERT_ERROR, "Store", "That isn't an address the store can use.", "OK");
        show_sources();
        return;
    }
    char url[STORE_URL_MAX + 16];
    snprintf(url, sizeof(url), "%skey.pub", S->new_url);
    if (!start(JOB_KEY, url, S->buf, 256, NULL, 200, "Getting its key...")) {
        show_sources();
    }
}

static void got_key(void)
{
    store_source_t src = {0};
    char hex[72] = "";
    snprintf(hex, sizeof(hex), "%.*s",
             store_get_bytes(&S->get) < 70 ? store_get_bytes(&S->get) : 70, S->buf);
    for (char *p = hex; *p; p++) {
        if (*p == '\n' || *p == '\r' || *p == ' ') {
            *p = '\0';
            break;
        }
    }
    stop_job();
    if (!store_hex32(hex, src.key)) {
        ui_alert(UI_ALERT_ERROR, "Store", "That address isn't an app source (it has no key.pub).",
                 "OK");
        show_sources();
        return;
    }
    char fp[40], q[240];
    store_fingerprint(src.key, fp);
    snprintf(
        q, sizeof(q),
        "Its key's fingerprint is:\n%s\n\nTrust it only if the source's owner gives the same one.",
        fp);
    if (ui_alert(UI_ALERT_CONFIRM, "Trust This Source?", q, "Trust|Cancel") != 0) {
        show_sources();
        return;
    }
    snprintf(src.url, sizeof(src.url), "%s", S->new_url);
    char name[40] = "";
    bool tls;
    char host[HTTP_HOST_MAX + 1] = "", path[HTTP_PATH_MAX + 1];
    uint16_t port;
    if (http_parse_url(src.url, &tls, host, sizeof(host), &port, path, sizeof(path))) {
        snprintf(name, sizeof(name), "%.39s", host);
    }
    ui_prompt("Add a Source", "Name:", name, sizeof(name));
    snprintf(src.name, sizeof(src.name), "%.39s", name[0] ? name : host);
    if (!store_source_add(&src)) {
        ui_alert(UI_ALERT_ERROR, "Store", "No room for another source (8 at most).", "OK");
    }
    show_sources();
}

static void delete_source(void)
{
    int r = s_src_table.sel;
    if (r < 0 || r >= S->nsources) {
        ui_alert(UI_ALERT_INFO, "Store", "Tap a source first.", "OK");
        return;
    }
    char q[120];
    snprintf(q, sizeof(q), "Remove %.40s? Its apps stay installed, but won't be updated.",
             S->sources[r].name);
    if (ui_alert(UI_ALERT_WARNING, "Store", q, "Remove|Cancel") == 0) {
        char ip[HAL_FS_PATH_MAX];
        cache_path(r, "json", ip, sizeof(ip));
        hal_fs_remove(ip);
        cache_path(r, "sig", ip, sizeof(ip));
        hal_fs_remove(ip);
        store_source_remove(S->sources[r].url);
    }
    show_sources();
}

/* ---- Events ---- */

static void job_done(void)
{
    job_t job = S->job;
    if (S->get.state == STORE_GET_FAILED) {
        LOG_W(TAG, "%s", S->get.error);
        if (job == JOB_INDEX || job == JOB_SIG) {
            S->bad_sources++;
            refresh_from(S->job_src + 1);
            return;
        }
        stop_job();
        if (job == JOB_PAGE) {
            show_app(S->job_app, NULL);
            return;
        }
        if (job == JOB_PKG) {
            hal_fs_remove(DOWNLOAD);
        }
        ui_alert(UI_ALERT_ERROR, "Store", S->get.error, "OK");
        if (job == JOB_KEY) {
            show_sources();
        } else if (job == JOB_PKG) {
            show_app(S->job_app, NULL);
        }
        return;
    }
    switch (job) {
    case JOB_INDEX:
        got_index();
        break;
    case JOB_SIG:
        got_sig();
        break;
    case JOB_PAGE:
        got_page();
        break;
    case JOB_PKG:
        got_package();
        break;
    case JOB_KEY:
        got_key();
        break;
    default:
        break;
    }
}

static void busy_handle(const evt_t *e)
{
    if (e->type == EVT_NET) {
        store_get_handle(&S->get, e);
    } else if (e->type == EVT_NIL) {
        store_get_tick(&S->get);
        if (S->job == JOB_PKG && S->get.state == STORE_GET_BUSY && S->apps[S->job_app].size) {
            ui_progress_draw(
                (int)((int64_t)store_get_bytes(&S->get) * 100 / S->apps[S->job_app].size), NULL);
        }
    } else if (ui_progress_event(e)) {
        /* a tap on the box */
    }
    if (ui_progress_cancelled()) {
        job_t job = S->job;
        stop_job();
        if (job == JOB_PKG) {
            hal_fs_remove(DOWNLOAD);
            show_app(S->job_app, NULL);
        } else if (job == JOB_PAGE) {
            show_app(S->job_app, NULL);
        } else if (job == JOB_KEY) {
            show_sources();
        } else {
            load_indexes();
            count_status();
            show_list();
        }
        return;
    }
    if (S->get.state == STORE_GET_DONE || S->get.state == STORE_GET_FAILED) {
        job_done();
    }
}

static void list_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show_list();
        return;
    }
    if (e->type == EVT_MENU) {
        if (e->ctl.id == CMD_REFRESH) {
            refresh();
        } else if (e->ctl.id == CMD_SOURCES) {
            show_sources();
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_TBL_SELECT && e->ctl.value < S->nrows) {
        open_app(S->rows[e->ctl.value]);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_REFRESH) {
        refresh();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_UPDATES) {
        S->updates_only = !S->updates_only;
        make_rows();
        show_list();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_SOURCES) {
        show_sources();
    }
}

static void app_page_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show_app(S->shown, NULL);
        return;
    }
    if (ui_form_handle(&s_app_form, e)) {
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    const store_app_t *a = &S->apps[S->shown];
    if (e->ctl.id == ID_INSTALL) {
        const pkg_t *p = pkg_find(a->id);
        if (p && !is_update(S->shown)) {
            os_switch_app(&p->app); /* Open */
        } else {
            install(S->shown);
        }
    } else if (e->ctl.id == ID_REMOVE) {
        remove_app(S->shown);
    } else if (e->ctl.id == ID_BACK) {
        make_rows();
        count_status();
        show_list();
    }
}

static void sources_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show_sources();
        return;
    }
    if (ui_form_handle(&s_src_form, e)) {
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    if (e->ctl.id == ID_ADD) {
        add_source();
    } else if (e->ctl.id == ID_DELETE) {
        delete_source();
    } else if (e->ctl.id == ID_DONE) {
        S->nsources = store_sources(S->sources, STORE_SOURCES_MAX);
        load_indexes();
        count_status();
        show_list();
    }
}

static void app_handle(const evt_t *e)
{
    if (!S) {
        return;
    }
    if (S->job != JOB_NONE) {
        busy_handle(e);
        return;
    }
    switch (S->screen) {
    case SCREEN_LIST:
        list_handle(e);
        break;
    case SCREEN_APP:
        app_page_handle(e);
        break;
    case SCREEN_SOURCES:
        sources_handle(e);
        break;
    }
}

static void app_start(void)
{
    S = os_app_alloc(sizeof(state_t));
    if (S) {
        S->apps = os_app_alloc(sizeof(store_app_t) * APPS_CAP);
        S->src_of = os_app_alloc(APPS_CAP);
        S->rows = os_app_alloc(sizeof(int) * APPS_CAP);
        S->buf = os_app_alloc(INDEX_CAP);
        S->page = os_app_alloc(PAGE_CAP);
        S->view = os_app_alloc(PAGE_CAP);
        S->work = os_app_alloc(store_work_size());
    }
    if (!S || !S->apps || !S->src_of || !S->rows || !S->buf || !S->page || !S->view || !S->work) {
        S = NULL;
        ui_alert(UI_ALERT_ERROR, "Store", "There isn't enough memory for the Store.", "OK");
        os_switch_app(os_home());
        return;
    }
    store_begin(S->work);
    S->get.fd = -1;
    S->desc_of = -1;
    s_table.top = 0;
    S->nsources = store_sources(S->sources, STORE_SOURCES_MAX);
    load_indexes();
    count_status();
    show_list();
}

static void app_stop(void)
{
    if (S && S->job != JOB_NONE) {
        store_get_cancel(&S->get);
        ui_progress_close();
        hal_fs_remove(DOWNLOAD);
    }
    store_end();
    S = NULL;
    os_set_timeout(-1);
}

const os_app_t store_app = {
    .name = "store",
    .title = "Store",
    .start = app_start,
    .handle = app_handle,
    .stop = app_stop,
    .draw_icon = icon_store,
    .categories = PDA_CAT_SYSTEM,
};
