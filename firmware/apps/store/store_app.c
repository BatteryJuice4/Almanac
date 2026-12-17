/*
 * store_app.c — the Store (docs/store.md): apps from the sources the user trusts.
 *
 * Three tabs: Apps (every source's apps, one row an app, with search and a category),
 * Installed (the card's apps and where each came from) and Updates (installed apps with a
 * newer version from the source they came from: Update on a row, or Update All). Each
 * source's index is checked against its pinned key; the last good copy, and the apps'
 * icons (checked against the index's sums), are kept in PDA/.cache/store/ so the lists
 * show without Wi-Fi. Refresh fetches the indexes again, then any new icons.
 *
 * A tap opens the app's page (fetched and checked against the index): icon, name, author,
 * Install / Update / Open, the version to install (every version the page lists) and,
 * when several sources have the app, which one; then its size, the permissions it asks
 * for, what's new (shown on a tap) and its description; Remove and Back. Sources lists
 * the sources: Add... asks for an address, fetches its key.pub and shows the key's
 * fingerprint before trusting it.
 *
 * Downloads go a step at a time between events (os/store.h), with a progress box whose
 * Cancel stops them. A package is written to PDA/.cache/store/download.pda, its SHA-256
 * and size compared with the signed index (or with the page, for an earlier version),
 * then installed (os/pkgzip.h), and its source recorded (os/store.h).
 */
#include "apps/store/store_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "hal.h"
#include "os/aout.h"
#include "os/part.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/pkg.h"
#include "os/pkgzip.h"
#include "os/store.h"
#include "os/store_idx.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/rich.h"
#include "ui/textcmp.h"
#include "ui/theme.h"

#define TAG "storeapp"

#define INDEX_CAP  (256 * 1024)
#define PAGE_CAP   (64 * 1024)
#define APPS_CAP   400
#define CATS_MAX   24
#define ICON_BYTES (PKG_ICON * PKG_ICON / 8)
#define ICON_DIR   STORE_CACHE_DIR "/icons"
#define DOWNLOAD   STORE_CACHE_DIR "/download.pda"
#define PKG_LIMIT  (8 * 1024 * 1024)
#define ROW_H      34

enum { TAB_APPS, TAB_INSTALLED, TAB_UPDATES };
enum {
    ID_TABS = 1,
    ID_SEARCH,
    ID_CAT,
    ID_TABLE,
    ID_SCROLL,
    ID_B1, /* Refresh, or Update All */
    ID_B2, /* Sources, or Refresh */
    ID_STATUS
};
enum {
    ID_HEAD = 1,
    ID_INSTALL,
    ID_VER_L,
    ID_VER,
    ID_SRC_L,
    ID_SRC,
    ID_SRC_T,
    ID_VIEW,
    ID_REMOVE,
    ID_BACK
};
enum { ID_SRC_TABLE = 1, ID_SRC_SCROLL, ID_ADD, ID_DELETE, ID_DONE };

typedef enum { SCREEN_LIST, SCREEN_APP, SCREEN_SOURCES } screen_t;

/* What the download under way is for. */
typedef enum {
    JOB_NONE,
    JOB_INDEX, /* a source's index.json */
    JOB_SIG,   /* then its index.sig */
    JOB_ICON,  /* an app's icon, after a refresh */
    JOB_PAGE,  /* an app's page */
    JOB_PKG,   /* an app's package */
    JOB_KEY,   /* a new source's key.pub */
} job_t;

typedef struct {
    store_source_t sources[STORE_SOURCES_MAX];
    int nsources;
    store_app_t *apps; /* every source's, in order */
    uint8_t *src_of;
    uint8_t *icons;    /* ICON_BYTES an entry */
    uint8_t *has_icon; /* an entry's icon is in `icons` */
    int napps;
    int *rows; /* the rows shown: an entry, or -1 - pkg index (Installed: in no source) */
    int nrows;
    int tab;
    int nupdates;
    char search[32];
    const char *cats[CATS_MAX + 1]; /* "All", then the categories */
    int ncats;
    char *buf; /* index, key and icon downloads */
    char *page;
    char *text; /* the page's texts (store_page_parse) */
    char *view; /* the app page's markup */
    store_get_t get;
    job_t job;
    int job_src;  /* the source being refreshed */
    int job_app;  /* the entry being installed or shown */
    int job_icon; /* the entry whose icon is being fetched */
    store_ver_t job_ver; /* the version being installed */
    int bad_sources;
    int refresh_failed;
    bool no_net; /* the refresh found no network: no icons either */
    char new_url[STORE_URL_MAX];
    char status[48];
    screen_t screen;
    /* the app page */
    int shown;    /* its entry */
    int page_of;  /* the entry `pg` belongs to, -1: none */
    store_page_t pg;
    store_ver_t vers[STORE_VERSIONS_MAX]; /* the versions offered, the newest first */
    int nvers;
    int sel_ver;
    bool show_new;              /* what's new is open */
    int others[STORE_SOURCES_MAX]; /* the entries of the sources that have the app */
    int nothers;
    char ver_items[STORE_VERSIONS_MAX][40];
    const char *ver_ptrs[STORE_VERSIONS_MAX];
    const char *src_ptrs[STORE_SOURCES_MAX];
    char src_text[48];
    /* updating several: entries, the one under way, and how it went */
    int queue[APPS_CAP];
    int nqueue, qpos, qdone;
    char qfailed[160];
    void *work; /* lent to os/store.c */
} state_t;

static state_t *S;

/* ---- Forms ---- */

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void src_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);

static char s_tab_text[3][24];
static const char *s_tab_items[3] = {s_tab_text[0], s_tab_text[1], s_tab_text[2]};
static ui_list_t s_tabs = {s_tab_items, 3, 0, 0, NULL, NULL};
static ui_field_t s_search_field = {.cap = 32, .editable = true, .no_words = true};
static ui_list_t s_cat_list;
static const uint8_t s_cols[] = {0, 48};
static const uint8_t s_cols_updates[] = {0, 62}; /* room for an Update button */
static ui_table_t s_table = {0, 2, 0, -1, ROW_H, s_cols, cell, NULL, ID_SCROLL};
static ui_scroll_t s_scroll;
static ui_widget_t s_w[] = {
    {ID_TABS, UI_TABS, 0, {2, 18, 236, 15}, NULL, NULL, 0, &s_tabs, UI_A_WIDE, UI_S_TABS_SEGMENT},
    {ID_SEARCH, UI_FIELD, 0, {2, 37, 150, 14}, NULL, NULL, 0, &s_search_field, UI_A_WIDE,
     UI_S_FIELD_SEARCH},
    {ID_CAT, UI_POPUP, 0, {158, 37, 80, 14}, "All", NULL, 0, &s_cat_list, UI_A_RIGHT},
    {ID_TABLE, UI_TABLE, 0, {0, 54, 228, 162}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_SCROLL, UI_SCROLL, 0, {230, 54, 10, 162}, NULL, NULL, 0, &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_B1, UI_BUTTON, 0, {2, 222, 60, 16}, "Refresh", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_B2, UI_BUTTON, 0, {66, 222, 52, 16}, "Sources", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_STATUS, UI_LABEL, UI_F_RIGHT, {122, 224, 116, 12}, "", &ui_font_small, 0, NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
};

enum { CMD_REFRESH = 1, CMD_SOURCES, CMD_UPDATE_ALL };
static const ui_menu_item_t s_items[] = {{CMD_REFRESH, "Refresh", 'R'},
                                         {CMD_UPDATE_ALL, "Update All", 'U'},
                                         {CMD_SOURCES, "Sources...", 'S'}};
static const ui_menu_t s_menus[] = {{"Store", s_items, 3}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static void list_draw(ui_form_t *f);
static ui_form_t s_form = {
    .title = "Store", .widgets = s_w, .count = 8, .menu = &s_menubar, .draw = list_draw};

static void head_draw(ui_widget_t *w);
static ui_gadget_t s_head = {head_draw, NULL};
static ui_rich_t s_rich;
static ui_list_t s_ver_list, s_src_list;
static ui_widget_t s_app_w[] = {
    {ID_HEAD, UI_GADGET, 0, {0, 16, 166, 36}, NULL, NULL, 0, &s_head, UI_A_WIDE},
    {ID_INSTALL, UI_BUTTON, 0, {170, 24, 66, 16}, "Install", &ui_font_bold, 0, NULL, UI_A_RIGHT},
    {ID_VER_L, UI_LABEL, 0, {2, 56, 46, 12}, "Version:", NULL, 0, NULL, 0},
    {ID_VER, UI_POPUP, 0, {50, 54, 150, 14}, "", NULL, 0, &s_ver_list, 0},
    {ID_SRC_L, UI_LABEL, 0, {2, 72, 46, 12}, "Source:", NULL, 0, NULL, 0},
    {ID_SRC, UI_POPUP, 0, {50, 70, 186, 14}, "", NULL, 0, &s_src_list, UI_A_WIDE},
    {ID_SRC_T, UI_LABEL, 0, {50, 72, 186, 12}, "", NULL, 0, NULL, UI_A_WIDE},
    {ID_VIEW, UI_RICH, 0, {0, 88, 240, 128}, NULL, NULL, 0, &s_rich, UI_A_WIDE | UI_A_TALL},
    {ID_REMOVE, UI_BUTTON, 0, {46, 222, 52, 16}, "Remove", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_BACK, UI_BUTTON, 0, {2, 222, 40, 16}, "Back", NULL, 0, NULL, UI_A_BOTTOM},
};
static char s_app_title[40];
static ui_form_t s_app_form = {.title = s_app_title, .widgets = s_app_w, .count = 10};

static const uint8_t s_src_cols[] = {0};
static ui_table_t s_src_table = {0, 1, 0, -1, 30, s_src_cols, src_cell, NULL, ID_SRC_SCROLL};
static ui_scroll_t s_src_scroll;
static ui_widget_t s_src_w[] = {
    {ID_SRC_TABLE, UI_TABLE, 0, {0, 18, 228, 198}, NULL, NULL, 0, &s_src_table,
     UI_A_WIDE | UI_A_TALL},
    {ID_SRC_SCROLL, UI_SCROLL, 0, {230, 18, 10, 198}, NULL, NULL, 0, &s_src_scroll,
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

/* An icon's file in the cache, by its sum. */
static void icon_path(const uint8_t sum[32], char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%02x%02x%02x%02x%02x%02x%02x%02x.pbm", ICON_DIR, sum[0], sum[1],
             sum[2], sum[3], sum[4], sum[5], sum[6], sum[7]);
}

/* The installed app's version, or NULL. */
static const char *installed(const char *id)
{
    const pkg_t *p = pkg_find(id);
    return p ? (p->info.version[0] ? p->info.version : "?") : NULL;
}

/* Whether the app was installed from entry i's source. */
static bool from_source_of(int i)
{
    char from[STORE_URL_MAX];
    return store_origin(S->apps[i].id, from, sizeof(from)) &&
           !strcmp(from, S->sources[S->src_of[i]].url);
}

/* An update: installed from this source, and the source's is newer. */
static bool is_update(int i)
{
    const store_app_t *a = &S->apps[i];
    const char *v = installed(a->id);
    return v && !a->too_new && from_source_of(i) && store_version_cmp(a->version, v) > 0;
}

/* The entry to show for an app: the source it came from, else the newest version a
 * source has that this system runs, else the first. -1 if no source has it. */
static int pick(const char *id)
{
    int best = -1;
    for (int i = 0; i < S->napps; i++) {
        const store_app_t *a = &S->apps[i];
        if (strcmp(a->id, id) != 0) {
            continue;
        }
        if (installed(id) && from_source_of(i)) {
            return i;
        }
        if (best < 0 || (S->apps[best].too_new && !a->too_new) ||
            (a->too_new == S->apps[best].too_new &&
             store_version_cmp(a->version, S->apps[best].version) > 0)) {
            best = i;
        }
    }
    return best;
}

static bool first_of_id(int i)
{
    for (int k = 0; k < i; k++) {
        if (!strcmp(S->apps[k].id, S->apps[i].id)) {
            return false;
        }
    }
    return true;
}

static bool matches(const store_app_t *a)
{
    int at, len;
    int c = s_cat_list.sel;
    if (c > 0 && c < S->ncats && strcmp(a->category, S->cats[c]) != 0) {
        return false;
    }
    return !S->search[0] || ui_str_find(a->name, S->search, &at, &len) ||
           ui_str_find(a->summary, S->search, &at, &len) ||
           ui_str_find(a->author, S->search, &at, &len);
}

static void count_updates(void)
{
    S->nupdates = 0;
    for (int i = 0; i < S->napps; i++) {
        S->nupdates += is_update(i);
    }
    snprintf(s_tab_text[0], sizeof(s_tab_text[0]), "Apps");
    snprintf(s_tab_text[1], sizeof(s_tab_text[1]), "Installed");
    if (S->nupdates) {
        snprintf(s_tab_text[2], sizeof(s_tab_text[2]), "Updates (%d)", S->nupdates);
    } else {
        snprintf(s_tab_text[2], sizeof(s_tab_text[2]), "Updates");
    }
}

static void make_rows(void)
{
    S->nrows = 0;
    if (S->tab == TAB_APPS) {
        for (int i = 0; i < S->napps; i++) {
            if (first_of_id(i)) {
                int e = pick(S->apps[i].id);
                if (matches(&S->apps[e])) {
                    S->rows[S->nrows++] = e;
                }
            }
        }
    } else if (S->tab == TAB_INSTALLED) {
        for (int k = 0; k < pkg_count() && S->nrows < APPS_CAP; k++) {
            int e = pick(pkg_get(k)->app.name);
            S->rows[S->nrows++] = e >= 0 ? e : -1 - k;
        }
    } else {
        for (int i = 0; i < S->napps; i++) {
            if (is_update(i)) {
                S->rows[S->nrows++] = i;
            }
        }
    }
    s_table.rows = (int16_t)S->nrows;
    s_table.sel = -1;
    if (s_table.top >= S->nrows) {
        s_table.top = 0;
    }
}

static void make_cats(void)
{
    S->cats[0] = "All";
    S->ncats = 1;
    for (int i = 0; i < S->napps && S->ncats <= CATS_MAX; i++) {
        const char *c = S->apps[i].category;
        bool seen = !c[0];
        for (int k = 1; k < S->ncats && !seen; k++) {
            seen = !strcmp(S->cats[k], c);
        }
        if (!seen) {
            S->cats[S->ncats++] = c;
        }
    }
    s_cat_list = (ui_list_t){S->cats, (int16_t)S->ncats, 0, 0, NULL, NULL};
    ui_form_get(&s_form, ID_CAT)->text = "All";
}

static void load_icons(void)
{
    static uint8_t b[PKG_PBM_MAX];
    memset(S->has_icon, 0, APPS_CAP);
    for (int i = 0; i < S->napps; i++) {
        if (!S->apps[i].has_icon) {
            continue;
        }
        char p[HAL_FS_PATH_MAX];
        icon_path(S->apps[i].icon_sha256, p, sizeof(p));
        int fd = hal_fs_open(p, HAL_FS_READ);
        if (fd < 0) {
            continue;
        }
        int n = hal_fs_read(fd, b, sizeof(b));
        hal_fs_close(fd);
        S->has_icon[i] = n > 0 && pkg_icon_from_pbm(b, n, S->icons + i * ICON_BYTES);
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
    S->page_of = -1;
    load_icons();
    make_cats();
    count_updates();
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
    char t[48] = "";
    int ids = 0;
    for (int i = 0; i < S->napps; i++) {
        ids += first_of_id(i);
    }
    if (!S->nsources) {
        t[0] = '\0';
    } else if (S->tab == TAB_APPS) {
        snprintf(t, sizeof(t), "%d app%s", ids, ids == 1 ? "" : "s");
    } else if (S->tab == TAB_INSTALLED) {
        snprintf(t, sizeof(t), "%d on the card", pkg_count());
    } else if (S->nupdates) {
        snprintf(t, sizeof(t), "%d to update", S->nupdates);
    }
    set_status(t);
}

/* An app's icon (the cached one, or the generic one). */
static void draw_icon(int e, int x, int y, bool sel)
{
    if (e >= 0 && S->has_icon[e]) {
        if (sel) {
            ui_fb_fill_rect(x, y, PKG_ICON, PKG_ICON, ui_role(UI_ROLE_SELECT_BG));
        }
        ui_fb_bitmap(x, y, S->icons + e * ICON_BYTES, PKG_ICON, PKG_ICON, PKG_ICON / 8,
                     ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
    } else {
        icon_generic(x, y, sel);
    }
}

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    if (row >= S->nrows) {
        return;
    }
    int e = S->rows[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const pkg_t *p = e < 0 ? pkg_get(-1 - e) : pkg_find(S->apps[e].id);
    const store_app_t *a = e >= 0 ? &S->apps[e] : NULL;
    if (col == 0) {
        if (a) {
            draw_icon(e, r.x + 1, r.y + 1, sel);
        } else if (!p || !pkg_draw_icon(&p->app, r.x + 1, r.y + 1, sel)) {
            icon_generic(r.x + 1, r.y + 1, sel);
        }
        const char *name = a ? a->name : p ? p->app.title : "?";
        char line[100];
        if (S->tab == TAB_UPDATES) {
            snprintf(line, sizeof(line), "%s to %s", p ? p->info.version : "?", a->version);
        } else if (S->tab == TAB_INSTALLED) {
            snprintf(line, sizeof(line), "%s", a ? S->sources[S->src_of[e]].name
                                                 : "Not from a source");
            if (a && !from_source_of(e)) {
                snprintf(line, sizeof(line), "In %.40s", S->sources[S->src_of[e]].name);
            }
        } else {
            snprintf(line, sizeof(line), "%s", a->summary[0] ? a->summary : a->author);
        }
        ui_text_draw_trunc(&ui_font_bold, r.x + 36, r.y + 2, name, r.w - 38, fg);
        ui_text_draw_trunc(&ui_font_std, r.x + 36, r.y + 17, line, r.w - 38, fg);
    } else {
        char right[32];
        const char *v = a ? installed(a->id) : p ? (p->info.version[0] ? p->info.version : "?")
                                                 : "";
        if (S->tab == TAB_UPDATES) {
            /* a button: tapping it updates the app */
            ui_rect_t b = ui_rect(r.x + 2, r.y + 9, r.w - 4, 16);
            ui_draw_round_rect(b, 4, fg);
            ui_draw_text_centered(&ui_font_std, b, "Update", fg);
        } else {
            if (a && a->too_new && !v) {
                snprintf(right, sizeof(right), "%s", a->other_cpu ? "can't run" : "too new");
            } else if (a && is_update(e)) {
                snprintf(right, sizeof(right), "Update");
            } else if (S->tab == TAB_INSTALLED || !a) {
                snprintf(right, sizeof(right), "%s", v ? v : "");
            } else if (v) {
                snprintf(right, sizeof(right), "Installed");
            } else {
                snprintf(right, sizeof(right), "%s", a->version);
            }
            int w = ui_text_width(&ui_font_small, right);
            ui_text_draw(&ui_font_small, r.x + r.w - 2 - w, r.y + 4, right, fg);
        }
    }
    if (!sel) {
        ui_draw_dotted_hline(r.x, r.y + r.h - 1, r.w, ui_role(UI_ROLE_TEXT));
    }
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    const char *l1 = NULL, *l2 = NULL;
    if (!S->nsources && S->tab != TAB_INSTALLED) {
        l1 = "No sources yet.";
        l2 = "Tap Sources to add one.";
    } else if (!S->nrows) {
        if (S->tab == TAB_UPDATES) {
            l1 = S->napps ? "Every app is up to date." : "No apps yet.";
            l2 = S->napps ? NULL : "Tap Refresh to look.";
        } else if (S->tab == TAB_INSTALLED) {
            l1 = "No apps on the card.";
        } else if (S->napps) {
            l1 = "Nothing matches.";
        } else {
            l1 = "No apps yet.";
            l2 = "Tap Refresh to look.";
        }
    }
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    if (l1) {
        ui_draw_text_centered(
            &ui_font_std, ui_anchor_rect(ui_rect(0, 110, 240, 16), UI_A_WIDE | UI_A_VCENTER), l1, c);
    }
    if (l2) {
        ui_draw_text_centered(&ui_font_std,
                              ui_anchor_rect(ui_rect(0, 128, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              l2, c);
    }
}

/* Moves a widget's top edge, keeping its bottom. */
static void set_top(ui_widget_t *w, int top)
{
    w->r.h = (int16_t)(w->r.h + w->r.y - top);
    w->r.y = (int16_t)top;
}

static void show_list(void)
{
    S->screen = SCREEN_LIST;
    s_form.track = -1;
    s_tabs.sel = (int16_t)S->tab;
    s_table.col_w = S->tab == TAB_UPDATES ? s_cols_updates : s_cols;
    bool apps = S->tab == TAB_APPS;
    ui_form_get(&s_form, ID_SEARCH)->flags = apps ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_form, ID_CAT)->flags = apps ? 0 : UI_F_HIDDEN;
    ui_form_layout(&s_form);
    set_top(ui_form_get(&s_form, ID_TABLE), apps ? 54 : 36);
    set_top(ui_form_get(&s_form, ID_SCROLL), apps ? 54 : 36);
    ui_widget_t *b1 = ui_form_get(&s_form, ID_B1), *b2 = ui_form_get(&s_form, ID_B2);
    if (S->tab == TAB_UPDATES) {
        b1->text = "Update All";
        b1->flags = S->nupdates ? 0 : UI_F_DISABLED;
        b2->text = "Refresh";
    } else {
        b1->text = "Refresh";
        b1->flags = 0;
        b2->text = "Sources";
    }
    count_status();
    ui_form_get(&s_form, ID_STATUS)->text = S->status;
    ui_form_draw(&s_form);
    ui_form_sync_scrollbars(&s_form);
}

/* ---- Downloads ---- */

static void job_done(void);
static void icons_from(int i);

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
            S->no_net = true;
            break; /* no use trying the others */
        }
    }
    S->refresh_failed = S->bad_sources; /* load_indexes counts afresh */
    stop_job();
    load_indexes();
    S->refresh_failed += S->bad_sources;
    icons_from(0);
}

/* The end of a refresh (after the icons). */
static void refresh_end(void)
{
    stop_job();
    load_indexes();
    show_list();
    if (S->refresh_failed) {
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
    S->no_net = false;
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

/* ---- Text ---- */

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

/* ---- Icons ---- */

/* Fetches the next icon the cache doesn't have, from entry i on; the refresh ends after the
 * last. */
static void icons_from(int i)
{
    if (S->no_net) {
        refresh_end();
        return;
    }
    for (; i < S->napps; i++) {
        const store_app_t *a = &S->apps[i];
        if (!a->has_icon || S->has_icon[i]) {
            continue;
        }
        char p[HAL_FS_PATH_MAX];
        icon_path(a->icon_sha256, p, sizeof(p));
        if (fs_exists(p)) {
            continue; /* another entry's, read at the end */
        }
        char url[STORE_URL_MAX + 48];
        snprintf(url, sizeof(url), "%sicons/%s.pbm", S->sources[S->src_of[i]].url, a->id);
        S->job_icon = i;
        bool ok;
        if (S->job == JOB_NONE) {
            ok = start(JOB_ICON, url, S->buf, PKG_PBM_MAX + 1, NULL, PKG_PBM_MAX, "Getting icons...");
        } else {
            S->job = JOB_ICON;
            ui_progress_draw(i * 100 / S->napps, "Getting icons...");
            ok = store_get(&S->get, url, S->buf, PKG_PBM_MAX + 1, NULL, PKG_PBM_MAX);
        }
        if (ok) {
            return;
        }
        LOG_W(TAG, "%s's icon: %s", a->id, S->get.error);
    }
    refresh_end();
}

static void got_icon(void)
{
    const store_app_t *a = &S->apps[S->job_icon];
    int n = store_get_bytes(&S->get);
    uint8_t h[32];
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, S->buf, (size_t)n);
    sha256_final(&s, h);
    if (!memcmp(h, a->icon_sha256, 32)) {
        char p[HAL_FS_PATH_MAX];
        icon_path(a->icon_sha256, p, sizeof(p));
        fs_mkdirs(ICON_DIR);
        fs_write_file(p, S->buf, n);
        S->has_icon[S->job_icon] = 1; /* not fetched again in this refresh */
    } else {
        LOG_W(TAG, "%s: its icon isn't the one the index lists", a->id);
    }
    icons_from(S->job_icon + 1);
}

/* ---- An app's page ---- */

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

static void head_draw(ui_widget_t *w)
{
    const store_app_t *a = &S->apps[S->shown];
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    draw_icon(S->shown, w->r.x + 2, w->r.y + 2, false);
    ui_text_draw_trunc(&ui_font_bold, w->r.x + 38, w->r.y + 3, a->name, w->r.w - 40, fg);
    char by[56];
    snprintf(by, sizeof(by), "%s", a->author[0] ? a->author : a->id);
    ui_text_draw_trunc(&ui_font_std, w->r.x + 38, w->r.y + 18, by, w->r.w - 40, fg);
}

/* The versions to offer: the page's, or only the index's when the page has none. */
static void make_versions(void)
{
    const store_app_t *a = &S->apps[S->shown];
    bool page = S->page_of == S->shown && S->pg.nversions > 0;
    S->nvers = page ? S->pg.nversions : 1;
    if (page) {
        memcpy(S->vers, S->pg.versions, sizeof(store_ver_t) * (size_t)S->nvers);
    } else {
        store_ver_t *v = &S->vers[0];
        memset(v, 0, sizeof(*v));
        snprintf(v->version, sizeof(v->version), "%s", a->version);
        snprintf(v->date, sizeof(v->date), "%s", a->updated);
        v->size = a->size;
        memcpy(v->sha256, a->sha256, 32);
        v->api = a->api;
        v->revision = a->revision;
        v->too_new = a->too_new;
        v->changes = S->page_of == S->shown ? S->pg.changes : 0;
    }
    /* the newest the index names is the one it signed itself */
    for (int k = 0; k < S->nvers; k++) {
        S->vers[k].too_new |= a->other_cpu; /* its older versions are taken to be alike */
        if (!strcmp(S->vers[k].version, a->version)) {
            S->vers[k].size = a->size;
            memcpy(S->vers[k].sha256, a->sha256, 32);
        }
    }
    const char *have = from_source_of(S->shown) ? installed(a->id) : NULL;
    S->sel_ver = 0;
    for (int k = 0; k < S->nvers; k++) {
        const store_ver_t *v = &S->vers[k];
        char ver[sizeof(v->version)];
        memcpy(ver, v->version, sizeof(ver));
        snprintf(S->ver_items[k], sizeof(S->ver_items[k]), "%s%s", ver,
                 v->too_new && !a->other_cpu           ? " (needs update)"
                 : have && !strcmp(have, v->version)   ? " (installed)"
                 : k == 0                              ? " (newest)"
                                                       : "");
        S->ver_ptrs[k] = S->ver_items[k];
    }
    /* the newest this system runs */
    while (S->sel_ver < S->nvers - 1 && S->vers[S->sel_ver].too_new) {
        S->sel_ver++;
    }
    if (S->vers[S->sel_ver].too_new) {
        S->sel_ver = 0;
    }
    s_ver_list = (ui_list_t){S->ver_ptrs, (int16_t)S->nvers, (int16_t)S->sel_ver, 0, NULL, NULL};
}

static void make_sources(void)
{
    const store_app_t *a = &S->apps[S->shown];
    S->nothers = 0;
    int sel = 0;
    for (int i = 0; i < S->napps && S->nothers < STORE_SOURCES_MAX; i++) {
        if (!strcmp(S->apps[i].id, a->id)) {
            if (i == S->shown) {
                sel = S->nothers;
            }
            S->others[S->nothers] = i;
            S->src_ptrs[S->nothers++] = S->sources[S->src_of[i]].name;
        }
    }
    s_src_list = (ui_list_t){S->src_ptrs, (int16_t)S->nothers, (int16_t)sel, 0, NULL, NULL};
    snprintf(S->src_text, sizeof(S->src_text), "%s", S->sources[S->src_of[S->shown]].name);
}

/* What the main button does for the chosen version. */
typedef enum { ACT_INSTALL, ACT_UPDATE, ACT_OLDER, ACT_REPLACE, ACT_OPEN, ACT_NONE } act_t;

static act_t action(void)
{
    const store_app_t *a = &S->apps[S->shown];
    const store_ver_t *v = &S->vers[S->sel_ver];
    const char *have = installed(a->id);
    if (v->too_new) {
        return have ? ACT_OPEN : ACT_NONE;
    }
    if (!have) {
        return ACT_INSTALL;
    }
    int c = store_version_cmp(v->version, have);
    if (c == 0) {
        return from_source_of(S->shown) ? ACT_OPEN : ACT_REPLACE;
    }
    return c > 0 ? ACT_UPDATE : ACT_OLDER;
}

static void permissions(char **o, char *end, uint8_t needs)
{
    append(o, end, "Permissions: ");
    if (!needs) {
        append(o, end, "none\\\n");
        return;
    }
    const char *names[] = {"the network", "your records", "your GPS tracks",
                           "the microphone"};
    bool first = true;
    for (int b = 0; b < 4; b++) {
        if (needs & (1 << b)) {
            append(o, end, first ? "" : ", ");
            append(o, end, names[b]);
            first = false;
        }
    }
    append(o, end, " (it asks you first)\\\n");
}

/* What the app needs of the device, and what of that is missing now. */
static void parts(char **o, char *end, const store_app_t *a)
{
    for (int pass = 0; pass < 2; pass++) {
        uint32_t set = pass ? a->parts_opt : a->parts;
        bool first = true;
        for (int f = 1; f < PDA_FEAT_COUNT; f++) {
            if (set & HAL_FEAT(f)) {
                append(o, end, first ? (pass ? "Can use: " : "Needs: ") : ", ");
                append(o, end, part_title(f));
                first = false;
            }
        }
        append(o, end, first ? "" : "\\\n");
        for (int f = 1; !pass && f < PDA_FEAT_COUNT; f++) {
            if ((set & HAL_FEAT(f)) && aout_feature_src(f) == PDA_HERE_NO) {
                const char *hint = part_src(PDA_FEAT_MODULES) ? part_module_hint(f) : NULL;
                append(o, end, "{r|Missing now: ");
                append(o, end, part_title(f));
                append(o, end, hint ? " (plug in " : " (this device has none");
                append(o, end, hint ? hint : "");
                append(o, end, ").}\\\n");
            }
        }
    }
}

/* Draws the page for the chosen version and source (the page fetched or not). */
static void draw_page(void)
{
    const store_app_t *a = &S->apps[S->shown];
    const store_ver_t *v = &S->vers[S->sel_ver];
    bool have_page = S->page_of == S->shown;
    char *o = S->view, *end = S->view + PAGE_CAP;
    char line[160], size[24];
    S->view[0] = '\0';
    if (a->summary[0]) {
        append(&o, end, "**");
        append_escaped(&o, end, a->summary);
        append(&o, end, "**\n\n");
    }
    size_text(v->size, size, sizeof(size));
    snprintf(line, sizeof(line), "Size: %s", size);
    append_escaped(&o, end, line);
    append(&o, end, "\\\n");
    if (v->date[0]) {
        snprintf(line, sizeof(line), "Released: %s", v->date);
        append_escaped(&o, end, line);
        append(&o, end, "\\\n");
    }
    parts(&o, end, a);
    permissions(&o, end, a->needs);
    const char *have = installed(a->id);
    if (have) {
        char from[STORE_URL_MAX];
        bool known = store_origin(a->id, from, sizeof(from));
        const char *src = NULL;
        for (int s = 0; known && s < S->nsources; s++) {
            if (!strcmp(S->sources[s].url, from)) {
                src = S->sources[s].name;
            }
        }
        if (src) {
            snprintf(line, sizeof(line), "Installed: %s, from %s", have, src);
        } else {
            snprintf(line, sizeof(line), "Installed: %s%s", have,
                     known ? ", from a source you removed" : "");
        }
        append_escaped(&o, end, line);
        append(&o, end, "\\\n");
    }
    append(&o, end, "\n");
    if (a->other_cpu) {
        append(&o, end, "{r|This app was not made for this device's processor.}\n\n");
    } else if (v->too_new) {
        append(&o, end, "{r|This version needs a newer system than this one.}\n\n");
    }
    const char *changes = have_page ? S->text + v->changes : "";
    if (changes[0]) {
        snprintf(line, sizeof(line), "[%s what's new in %s](new)", S->show_new ? "Hide" : "Show",
                 v->version);
        append(&o, end, line);
        append(&o, end, "\n\n");
        if (S->show_new) {
            append_markdown(&o, end, changes);
            append(&o, end, "\n\n");
        }
    }
    const char *desc = have_page ? S->text + S->pg.description : "";
    if (desc[0]) {
        append_markdown(&o, end, desc);
        append(&o, end, "\n");
    }
    s_rich =
        (ui_rich_t){.text = S->view, .len = (uint16_t)strlen(S->view), .height = -1, .bar = -1};

    static const char *const labels[] = {"Install", "Update", "Install", "Install", "Open", ""};
    act_t act = action();
    ui_widget_t *inst = ui_form_get(&s_app_form, ID_INSTALL);
    inst->text = labels[act];
    inst->flags = act == ACT_NONE ? UI_F_HIDDEN : 0;
    ui_widget_t *vw = ui_form_get(&s_app_form, ID_VER);
    vw->text = S->ver_ptrs[S->sel_ver];
    s_ver_list.sel = (int16_t)S->sel_ver;
    bool many = S->nothers > 1;
    ui_form_get(&s_app_form, ID_SRC)->flags = many ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_app_form, ID_SRC)->text = S->src_ptrs[s_src_list.sel];
    ui_form_get(&s_app_form, ID_SRC_T)->flags = many ? UI_F_HIDDEN : 0;
    ui_form_get(&s_app_form, ID_SRC_T)->text = S->src_text;
    ui_form_get(&s_app_form, ID_REMOVE)->flags = have ? 0 : UI_F_HIDDEN;
    s_app_form.track = -1;
    ui_form_draw(&s_app_form);
}

static void show_app(int i)
{
    S->screen = SCREEN_APP;
    if (S->shown != i) {
        S->show_new = false;
    }
    S->shown = i;
    snprintf(s_app_title, sizeof(s_app_title), "%s", S->apps[i].name);
    make_versions();
    make_sources();
    draw_page();
}

static void open_app(int i)
{
    const store_app_t *a = &S->apps[i];
    S->job_app = i;
    if (!a->has_page || S->page_of == i) {
        show_app(i);
        return;
    }
    char url[STORE_URL_MAX + 48];
    snprintf(url, sizeof(url), "%sapps/%s.json", S->sources[S->src_of[i]].url, a->id);
    if (!start(JOB_PAGE, url, S->page, PAGE_CAP, NULL, PAGE_CAP - 1, "Getting its page...")) {
        show_app(i);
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
    S->page_of = -1;
    if (memcmp(h, a->page_sha256, 32) != 0) {
        LOG_W(TAG, "%s: its page isn't the one the index lists", a->id);
    } else if (store_page_parse(S->page, (size_t)n, &S->pg, S->text, PAGE_CAP)) {
        S->page_of = S->job_app;
    }
    stop_job();
    show_app(S->job_app);
}

/* ---- Installing ---- */

static void next_in_queue(void);

static void download(int i, const store_ver_t *v, const char *what)
{
    char url[STORE_URL_MAX + 64];
    snprintf(url, sizeof(url), "%spkg/%s.%s.pda", S->sources[S->src_of[i]].url, S->apps[i].id,
             v->version);
    fs_mkdirs(STORE_CACHE_DIR);
    S->job_app = i;
    S->job_ver = *v;
    int32_t limit = (int32_t)(v->size < PKG_LIMIT ? v->size : PKG_LIMIT);
    if (S->job == JOB_NONE) {
        if (!start(JOB_PKG, url, NULL, 0, DOWNLOAD, limit, what) && S->nqueue) {
            S->nqueue = 0; /* no network: the rest would fail the same way */
            show_list();
        }
    } else {
        S->job = JOB_PKG;
        ui_progress_draw(0, what);
        if (!store_get(&S->get, url, NULL, 0, DOWNLOAD, limit)) {
            snprintf(S->qfailed, sizeof(S->qfailed), "%s: %s", S->apps[i].name, S->get.error);
            S->qpos++;
            next_in_queue();
        }
    }
}

static void install(void)
{
    const store_app_t *a = &S->apps[S->shown];
    const store_ver_t *v = &S->vers[S->sel_ver];
    const char *have = installed(a->id);
    const char *src = S->sources[S->src_of[S->shown]].name;
    char q[300], size[24];
    size_text(v->size, size, sizeof(size));
    bool other = have && !from_source_of(S->shown);
    switch (action()) {
    case ACT_INSTALL:
        snprintf(q, sizeof(q), "Install %.30s %s from %.30s (%s)?", a->name, v->version, src, size);
        break;
    case ACT_UPDATE:
        snprintf(q, sizeof(q), "Update %.30s from %s to %s (%s)? Its data is kept.", a->name, have,
                 v->version, size);
        break;
    case ACT_OLDER:
        snprintf(q, sizeof(q),
                 "Go back from %.30s %s to the older %s (%s)? Its data is kept, but an older "
                 "version might not read it.",
                 a->name, have, v->version, size);
        break;
    case ACT_REPLACE:
        snprintf(q, sizeof(q), "Replace %.30s %s with the same version from %.30s (%s)? Its data is "
                 "kept.", a->name, have, src, size);
        break;
    default:
        return;
    }
    if (other) {
        size_t n = strlen(q);
        snprintf(q + n, sizeof(q) - n, " It came from somewhere else; its updates will come from "
                 "%.30s.", src);
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Store", q, "OK|Cancel") != 0) {
        draw_page();
        return;
    }
    S->nqueue = 0;
    download(S->shown, v, "Downloading...");
}

/* The index's newest version of entry i. */
static store_ver_t newest_of(int i)
{
    const store_app_t *a = &S->apps[i];
    store_ver_t v = {0};
    snprintf(v.version, sizeof(v.version), "%s", a->version);
    v.size = a->size;
    memcpy(v.sha256, a->sha256, 32);
    return v;
}

static void next_in_queue(void)
{
    if (S->qpos >= S->nqueue) {
        int n = S->nqueue, done = S->qdone;
        S->nqueue = 0;
        stop_job();
        load_indexes();
        show_list();
        if (done < n) {
            char m[240];
            snprintf(m, sizeof(m), "%d of %d updated. %s", done, n, S->qfailed);
            ui_alert(UI_ALERT_ERROR, "Store", m, "OK");
        }
        return;
    }
    int i = S->queue[S->qpos];
    char what[80];
    snprintf(what, sizeof(what), "Updating %d of %d: %.30s", S->qpos + 1, S->nqueue,
             S->apps[i].name);
    store_ver_t v = newest_of(i);
    download(i, &v, what);
}

/* Updates the given entries one after another. */
static void update_many(const int *entries, int n, bool ask)
{
    if (!n) {
        return;
    }
    uint32_t bytes = 0;
    for (int k = 0; k < n; k++) {
        bytes += S->apps[entries[k]].size;
    }
    if (ask) {
        char q[120], size[24];
        size_text(bytes, size, sizeof(size));
        snprintf(q, sizeof(q), "Update %d app%s (%s)? Their data is kept.", n, n == 1 ? "" : "s",
                 size);
        if (ui_alert(UI_ALERT_CONFIRM, "Store", q, "OK|Cancel") != 0) {
            show_list();
            return;
        }
    }
    memcpy(S->queue, entries, sizeof(int) * (size_t)n);
    S->nqueue = n;
    S->qpos = 0;
    S->qdone = 0;
    S->qfailed[0] = '\0';
    next_in_queue();
}

static void update_all(void)
{
    int n = 0;
    static int all[APPS_CAP];
    for (int i = 0; i < S->napps; i++) {
        if (is_update(i)) {
            all[n++] = i;
        }
    }
    if (!n) {
        ui_alert(UI_ALERT_INFO, "Store", "Every app is up to date.", "OK");
        return;
    }
    update_many(all, n, true);
}

static void got_package(void)
{
    const store_app_t *a = &S->apps[S->job_app];
    const store_ver_t *v = &S->job_ver;
    bool ok =
        (uint32_t)store_get_bytes(&S->get) == v->size && !memcmp(S->get.digest, v->sha256, 32);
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
    if (ok && rc == PKGZIP_OK) {
        store_set_origin(a->id, S->sources[S->src_of[S->job_app]].url);
        LOG_I(TAG, "installed %s %s", a->id, v->version);
    }
    if (S->nqueue) {
        if (ok && rc == PKGZIP_OK) {
            S->qdone++;
        } else {
            snprintf(S->qfailed, sizeof(S->qfailed), "%s: %s.", a->name,
                     ok ? pkgzip_error(rc) : "not the package the list names");
        }
        S->qpos++;
        next_in_queue();
        return;
    }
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
    }
    count_updates();
    show_app(S->job_app);
}

static void remove_app(const char *id, const char *name)
{
    char q[160];
    snprintf(q, sizeof(q), "Remove %.30s and its data?", name);
    if (ui_alert(UI_ALERT_WARNING, "Store", q, "Remove|Cancel") != 0) {
        return;
    }
    if (pkg_remove(id) < 0) {
        ui_alert(UI_ALERT_ERROR, "Store", "It couldn't be removed from the card.", "OK");
    } else {
        store_set_origin(id, NULL);
    }
    count_updates();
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
        if (job == JOB_ICON) {
            icons_from(S->job_icon + 1);
            return;
        }
        if (job == JOB_PKG) {
            hal_fs_remove(DOWNLOAD);
            if (S->nqueue) {
                snprintf(S->qfailed, sizeof(S->qfailed), "%s: %s", S->apps[S->job_app].name,
                         S->get.error);
                S->qpos++;
                next_in_queue();
                return;
            }
        }
        stop_job();
        if (job == JOB_PAGE) {
            show_app(S->job_app);
            return;
        }
        ui_alert(UI_ALERT_ERROR, "Store", S->get.error, "OK");
        if (job == JOB_KEY) {
            show_sources();
        } else if (job == JOB_PKG) {
            show_app(S->job_app);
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
    case JOB_ICON:
        got_icon();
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
        if (S->job == JOB_PKG && S->get.state == STORE_GET_BUSY && S->job_ver.size) {
            ui_progress_draw((int)((int64_t)store_get_bytes(&S->get) * 100 / S->job_ver.size),
                             NULL);
        }
    } else if (ui_progress_event(e)) {
        /* a tap on the box */
    }
    if (ui_progress_cancelled()) {
        job_t job = S->job;
        stop_job();
        if (job == JOB_PKG) {
            hal_fs_remove(DOWNLOAD);
            if (S->nqueue) {
                S->nqueue = 0;
                load_indexes();
                show_list();
            } else {
                show_app(S->job_app);
            }
        } else if (job == JOB_PAGE) {
            show_app(S->job_app);
        } else if (job == JOB_KEY) {
            show_sources();
        } else {
            load_indexes();
            show_list();
        }
        return;
    }
    if (S->get.state == STORE_GET_DONE || S->get.state == STORE_GET_FAILED) {
        job_done();
    }
}

static void open_row(int row)
{
    int e = S->rows[row];
    if (e >= 0) {
        open_app(e);
        return;
    }
    const pkg_t *p = pkg_get(-1 - e);
    char m[160];
    snprintf(m, sizeof(m), "%.30s %s isn't in any of your sources, so the Store can't update it.",
             p->app.title, p->info.version);
    int b = ui_alert(UI_ALERT_INFO, "Store", m, "Open|Remove|Cancel");
    if (b == 0) {
        os_switch_app(&p->app);
        return;
    }
    if (b == 1) {
        char id[PKG_ID_MAX + 1], name[40];
        snprintf(id, sizeof(id), "%s", p->app.name);
        snprintf(name, sizeof(name), "%s", p->app.title);
        remove_app(id, name);
        make_rows();
    }
    show_list();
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
        } else if (e->ctl.id == CMD_UPDATE_ALL) {
            update_all();
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_TBL_SELECT && e->ctl.id == ID_TABLE && e->ctl.value < S->nrows) {
        if (S->tab == TAB_UPDATES && e->ctl.col == 1) {
            update_many(&S->rows[e->ctl.value], 1, false);
        } else {
            open_row(e->ctl.value);
        }
    } else if (e->type == EVT_LST_SELECT && e->ctl.id == ID_TABS) {
        S->tab = e->ctl.value;
        s_table.top = 0;
        make_rows();
        show_list();
    } else if (e->type == EVT_FLD_CHANGED && e->ctl.id == ID_SEARCH) {
        make_rows();
        ui_form_draw(&s_form);
        ui_form_sync_scrollbars(&s_form);
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_CAT) {
        make_rows();
        show_list();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_B1) {
        if (S->tab == TAB_UPDATES) {
            update_all();
        } else {
            refresh();
        }
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_B2) {
        if (S->tab == TAB_UPDATES) {
            refresh();
        } else {
            show_sources();
        }
    }
}

static void app_page_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW || e->type == EVT_FEATURE) { /* what is missing may have changed */
        draw_page();
        return;
    }
    if (ui_form_handle(&s_app_form, e)) {
        return;
    }
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_VER) {
        S->sel_ver = e->ctl.value;
        draw_page();
        return;
    }
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_SRC) {
        int i = S->others[e->ctl.value];
        if (i != S->shown) {
            open_app(i);
        }
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    const store_app_t *a = &S->apps[S->shown];
    if (e->ctl.id == ID_VIEW && e->ctl.value == 1) { /* the what's new link: the first */
        S->show_new = !S->show_new;
        draw_page();
    } else if (e->ctl.id == ID_INSTALL) {
        const pkg_t *p = pkg_find(a->id);
        if (action() == ACT_OPEN && p) {
            os_switch_app(&p->app);
        } else {
            install();
        }
    } else if (e->ctl.id == ID_REMOVE) {
        remove_app(a->id, a->name);
        show_app(S->shown);
    } else if (e->ctl.id == ID_BACK) {
        count_updates();
        make_rows();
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
        memset(S, 0, sizeof(*S));
        S->apps = os_app_alloc_raw(sizeof(store_app_t) * APPS_CAP);
        S->src_of = os_app_alloc(APPS_CAP);
        S->icons = os_app_alloc(ICON_BYTES * APPS_CAP);
        S->has_icon = os_app_alloc(APPS_CAP);
        S->rows = os_app_alloc(sizeof(int) * APPS_CAP);
        S->buf = os_app_alloc_raw(INDEX_CAP);
        S->page = os_app_alloc_raw(PAGE_CAP);
        S->text = os_app_alloc_raw(PAGE_CAP);
        S->view = os_app_alloc_raw(PAGE_CAP);
        S->work = os_app_alloc(store_work_size());
    }
    if (!S || !S->apps || !S->src_of || !S->icons || !S->has_icon || !S->rows || !S->buf ||
        !S->page || !S->text || !S->view || !S->work) {
        S = NULL;
        ui_alert(UI_ALERT_ERROR, "Store", "There isn't enough memory for the Store.", "OK");
        os_switch_app(os_home());
        return;
    }
    store_begin(S->work);
    S->get.fd = -1;
    S->page_of = -1;
    S->shown = -1;
    S->tab = TAB_APPS;
    S->search[0] = '\0';
    s_search_field.buf = S->search;
    s_search_field.len = 0;
    s_search_field.cursor = 0;
    s_table.top = 0;
    S->nsources = store_sources(S->sources, STORE_SOURCES_MAX);
    load_indexes();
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
