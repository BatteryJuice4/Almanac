/*
 * launcher — the home screen. Columns of icons with their names; tap one to open the app.
 * The title tab shows the time; the popup at the top right picks a category (All, the
 * user's categories, Unfiled, Edit Categories...). Options > Sort Apps orders the grid by
 * name, date first listed, size, or groups it under category headings. Up/down buttons or
 * the scroll bar page through it. The quick buttons in the title row: launcher_panel.c. Holding the pen on an icon opens its options
 * (launcher_app_options). Categories are kept on the card (launcher_db.h); the
 * category shown and the order are system settings.
 */
#include "apps/launcher/launcher.h"

#include "os/safe.h"
#include "os/dt.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "apps/launcher/launcher_db.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/glance.h"
#include "os/keypad.h"
#include "ui/phonebar.h"
#include "os/pkg.h"
#include "os/recent.h"
#include "os/recid.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/toast.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "os/torch.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"

static bool phone(void)
{
    return hal_keypad() == HAL_KEYPAD_PHONE;
}

static bool offered(const os_app_t *a)
{
    return !(a->flags & OS_APP_HIDDEN) && !(phone() && (a->flags & OS_APP_NEEDS_PEN)) &&
           !(!phone() && (a->flags & OS_APP_NEEDS_CALLS)) &&
           !((a->flags & OS_APP_NEEDS_TORCH) && !torch_present());
}

/* Designed as 4 x 3 cells of 57 x 66 in the 240 x 240 app area; a bigger area fits more
 * cells (at least that size each) and shares out the spare pixels. */
#define DESIGN_COLS 4
#define DESIGN_ROWS 3
#define MIN_CELL_W  57
#define MIN_CELL_H  (phone() ? 65 : DESIGN_CELL_H) /* a phone's app area has room for four rows */
#define DESIGN_CELL_H 66
#define GRID_X_DESIGN 1
#define GRID_X      (s_w[0].r.x) /* the grid gadget: moved by Left-handed (ui/theme.h) */
#define GRID_Y      22
#define PANEL_X     75 /* the quick buttons (launcher_panel.c), after the time's tab */
#define COLS        (s_w[0].r.w / MIN_CELL_W)
#define ROWS        (s_w[0].r.h / MIN_CELL_H)
#define CELL_W      (s_w[0].r.w / COLS)
#define CELL_H      (s_w[0].r.h / ROWS)
#define HEAD_H      16 /* a category heading row (sorted by category) */
#define GRID_TOP    (s_w[0].r.y) /* GRID_Y, or lower under the glance cards */
#define GLANCE_H    48 /* the glance cards' strip (os/glance.h), when the user turned them on */
#define GLANCE_W    108 /* a card at least */
#define PAGER_W     14  /* the arrows when there are more cards than fit */

enum { ID_GRID = 1, ID_SCROLL, ID_CAT, ID_PANEL, ID_GLANCE };
enum { CMD_DELETE = 1, CMD_CATEGORY, CMD_SORT, CMD_EDIT_CATS, CMD_PANEL, CMD_SHOW, CMD_TORCH };

/* View: the apps shown, in order, laid out in rows (headings and rows of icons). */
typedef struct {
    int16_t first; /* view index of its first app (headings: of the group's first) */
    int16_t n;     /* apps in the row; 0 = a heading */
    int16_t cat;   /* headings: the category (LDB_UNFILED for Unfiled) */
} row_t;

static int s_builtin;    /* visible built-in apps */
static int s_all;        /* those plus the installed apps */
static int16_t *s_view;  /* app indexes (see app_of()) shown, in order */
static int s_nview;
static row_t *s_rows;
static int s_nrows;
static size_t s_view_mark; /* app heap mark before the view */
static int s_sort;         /* LAUNCHER_SORT_* */
static int s_filter = LAUNCHER_ALL; /* LAUNCHER_ALL, LDB_UNFILED or a category */
static bool s_recent;      /* Recent for now (Home tapped here): not a saved choice */
static char s_typed[24];   /* letters typed: only the apps they begin a word of */
static int s_top_row;
static int s_pressed = -1; /* view index under the pen */
static int s_cursor;       /* a phone: the icon the arrow keys are on */
static int s_down = -1;    /* view index the pen went down on */
static char s_title[32];
static char s_cat_text[LDB_CAT_NAME_MAX + 8];
static const char **s_cat_items; /* the popup's rows */
static ui_list_t s_cat_list;

static void grid_draw(ui_widget_t *w);
static bool grid_handle(ui_widget_t *w, const evt_t *e);

static ui_gadget_t s_grid = {grid_draw, grid_handle};
static void panel_draw(ui_widget_t *w);
static bool panel_handle(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_panel = {panel_draw, panel_handle};
static void glance_draw(ui_widget_t *w);
static bool glance_handle(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_glance = {glance_draw, glance_handle};
static bool s_glance_shown;  /* the strip is there (the grid moved down) */
static int s_glance_first;   /* the first card shown */
static int s_glance_down = -1; /* the card under the pen; -2, -3: the arrows */
static bool s_said; /* a line about a switch is showing */
static void refresh_clock(bool draw);
static ui_scroll_t s_scroll;

static ui_widget_t s_w[] = {
    {ID_GRID, UI_GADGET, UI_F_HOLD, {GRID_X_DESIGN, GRID_Y, DESIGN_COLS * MIN_CELL_W, DESIGN_ROWS * DESIGN_CELL_H},
     NULL, NULL, 0, &s_grid, UI_A_FILL},
    {ID_SCROLL, UI_SCROLL, 0, {230, GRID_Y, 10, DESIGN_ROWS * DESIGN_CELL_H}, NULL, NULL, 0, &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_CAT, UI_POPUP, 0, {150, 0, 88, 16}, s_cat_text, NULL, 0, &s_cat_list, UI_A_RIGHT},
    {ID_PANEL, UI_GADGET, UI_F_HOLD, {PANEL_X, 0, 120, 15}, NULL, NULL, 0, &s_panel},
    {ID_GLANCE, UI_GADGET, UI_F_HIDDEN, {1, GRID_Y - 2, 238, GLANCE_H - 5}, NULL, NULL, 0, &s_glance,
     UI_A_WIDE},
};

static const ui_menu_item_t s_app_items[] = {
    {CMD_DELETE, "Delete App...", 'D'},
    {CMD_CATEGORY, "Category...", 'C'},
};
static const ui_menu_item_t s_opt_items[] = {
    {CMD_SORT, "Sort Apps...", 'S'},
    {CMD_EDIT_CATS, "Edit Categories...", 'E'},
    {CMD_PANEL, "Quick Buttons...", 'Q'},
};
/* A phone has no quick buttons: its flashlight is switched here (the last item, if it has one). */
static ui_menu_item_t s_phone_items[] = { /* the category popup can't be tapped */
    {CMD_SHOW, "Show...", 'W'},
    {CMD_SORT, "Sort Apps...", 'S'},
    {CMD_EDIT_CATS, "Edit Categories...", 'E'},
    {CMD_TORCH, "Flashlight On", 'L'},
};
static ui_menu_t s_phone_menus[] = {{"Options", s_phone_items, 3}, {"App", s_app_items, 2}};
static const ui_menubar_t s_phone_menubar = {s_phone_menus, 2};
static const ui_menu_t s_menus[] = {{"App", s_app_items, 2}, {"Options", s_opt_items, 3}};
static const ui_menubar_t s_menubar = {s_menus, 2};

static ui_form_t s_form = {.title = s_title, .widgets = s_w, .count = 5, .menu = &s_menubar};

void launcher_format_time(int64_t secs, char *out, int size)
{
    int64_t day = secs % 86400;
    if (day < 0) {
        day += 86400;
    }
    int h = (int)(day / 3600), m = (int)(day / 60 % 60);
    dt_format_time(h, m, out, size);
}

/* ---- Apps ------------------------------------------------------------------------------ */

/* App `k` of all of them: the visible built-in apps, then the installed apps. */
static const os_app_t *app_of(int k)
{
    if (k >= s_builtin) {
        return &pkg_get(k - s_builtin)->app;
    }
    for (int i = 0; i < apps_builtin_count; i++) {
        if (offered(apps_builtin[i]) && k-- == 0) {
            return apps_builtin[i];
        }
    }
    return NULL;
}

const char *launcher_app_title(const os_app_t *app)
{
    return tr_fixed(app->title ? app->title : app->name);
}

int launcher_strcmp_ci(const char *a, const char *b)
{
    return ui_str_collate(a, b); /* letters first, then accents, then case */
}

/* ---- View ------------------------------------------------------------------------------ */

typedef struct {
    const char *title;
    int64_t seen;
    uint32_t bytes;
    int16_t k, cat;
} sort_key_t;

static int s_cmp_sort; /* s_sort, or the view's own order */
static int s_ncats; /* for the category order */

static int by_name(const sort_key_t *a, const sort_key_t *b)
{
    int c = launcher_strcmp_ci(a->title, b->title);
    return c ? c : a->k - b->k;
}

static int cmp_keys(const void *pa, const void *pb)
{
    const sort_key_t *a = pa, *b = pb;
    switch (s_cmp_sort) {
    case LAUNCHER_SORT_ZA:
        return by_name(b, a);
    case LAUNCHER_SORT_NEWEST:
    case LAUNCHER_SORT_OLDEST:
        if (a->seen != b->seen) {
            bool newer = a->seen > b->seen;
            return (newer == (s_cmp_sort == LAUNCHER_SORT_NEWEST)) ? -1 : 1;
        }
        return by_name(a, b);
    case LAUNCHER_SORT_LARGEST:
    case LAUNCHER_SORT_SMALLEST:
        if (a->bytes != b->bytes) {
            bool bigger = a->bytes > b->bytes;
            return (bigger == (s_cmp_sort == LAUNCHER_SORT_LARGEST)) ? -1 : 1;
        }
        return by_name(a, b);
    case LAUNCHER_SORT_CATEGORY: {
        /* The user's categories in their order, then Unfiled. */
        int ca = a->cat < 0 ? s_ncats : a->cat, cb = b->cat < 0 ? s_ncats : b->cat;
        return ca != cb ? ca - cb : by_name(a, b);
    }
    default:
        return by_name(a, b);
    }
}

static int total_rows(void);

/* Whether a word of the title begins with what was typed. */
static bool typed_fits(const char *title)
{
    for (const char *p = title; *p; p++) {
        if ((p == title || p[-1] == ' ') && ui_str_starts(p, s_typed, NULL)) {
            return true;
        }
    }
    return false;
}

static bool in_view(const os_app_t *app, int cat)
{
    if (s_typed[0]) {
        return typed_fits(launcher_app_title(app)); /* of all apps */
    }
    if (s_recent || s_filter == LAUNCHER_RECENT) {
        return recent_rank(app->name) >= 0;
    }
    return s_filter == LAUNCHER_ALL ||
           (s_filter == LAUNCHER_FAVORITES ? launcher_db_favorite(app->name) : cat == s_filter);
}

/* Rebuilds the list of apps shown and its rows (after any change to apps, categories,
 * the filter or the order). */
static void build_view(void)
{
    os_app_heap_release(s_view_mark);
    s_builtin = 0;
    for (int i = 0; i < apps_builtin_count; i++) {
        s_builtin += offered(apps_builtin[i]);
    }
    s_all = s_builtin + pkg_count();
    /* Apps the user has not placed go by their own categories (which may make some). */
    for (int k = 0; k < s_all; k++) {
        const os_app_t *app = app_of(k);
        launcher_db_place(app->name, app->categories);
    }
    if (launcher_db_dirty() && launcher_db_writable()) {
        launcher_db_save();
    }
    s_ncats = launcher_db_cat_count();
    if (s_filter >= s_ncats) {
        s_filter = LAUNCHER_ALL;
    }
    bool recents = !s_typed[0] && (s_recent || s_filter == LAUNCHER_RECENT);
    s_nview = s_nrows = 0;
    size_t mark = os_app_heap_mark();
    sort_key_t *keys = os_app_alloc((size_t)(s_all ? s_all : 1) * sizeof(sort_key_t));
    if (!keys) {
        return;
    }
    for (int k = 0; k < s_all; k++) {
        const os_app_t *app = app_of(k);
        int cat = launcher_db_app_cat(app->name);
        if (!in_view(app, cat)) {
            continue;
        }
        const pkg_t *p = pkg_of(app);
        keys[s_nview++] = (sort_key_t){.title = launcher_app_title(app),
                                  .seen = p ? launcher_db_app_seen(app->name) : 0,
                                  .bytes = p ? p->bytes : 0,
                                  .k = (int16_t)k,
                                  .cat = (int16_t)cat};
        if (recents) {
            keys[s_nview - 1].seen = -recent_rank(app->name);
        }
    }
    s_cmp_sort = s_typed[0] ? LAUNCHER_SORT_AZ : recents ? LAUNCHER_SORT_NEWEST : s_sort;
    qsort(keys, (size_t)s_nview, sizeof(sort_key_t), cmp_keys);

    /* The view goes where the keys were (it is smaller): copy it out, then lay out rows. */
    int16_t *view = (int16_t *)keys;
    int16_t *cats = os_app_alloc((size_t)(s_nview ? s_nview : 1) * sizeof(int16_t));
    if (!cats) {
        os_app_heap_release(mark);
        s_nview = 0;
        return;
    }
    for (int i = 0; i < s_nview; i++) {
        int16_t k = keys[i].k, c = keys[i].cat;
        view[i] = k;
        cats[i] = c;
    }
    int cols = COLS;
    int max_rows = s_nview / cols + 1 + (s_cmp_sort == LAUNCHER_SORT_CATEGORY ? 2 * (s_ncats + 1) : 0);
    row_t *rows = os_app_alloc((size_t)max_rows * sizeof(row_t));
    if (!rows) {
        os_app_heap_release(mark);
        s_nview = 0;
        return;
    }
    for (int i = 0; i < s_nview;) {
        if (s_cmp_sort == LAUNCHER_SORT_CATEGORY && (i == 0 || cats[i] != cats[i - 1])) {
            rows[s_nrows++] = (row_t){(int16_t)i, 0, cats[i]};
        }
        int n = 0;
        while (n < cols && i + n < s_nview &&
               (s_cmp_sort != LAUNCHER_SORT_CATEGORY || cats[i + n] == cats[i])) {
            n++;
        }
        rows[s_nrows++] = (row_t){(int16_t)i, (int16_t)n, cats[i]};
        i += n;
    }
    s_view = view;
    s_rows = rows;
    int max = total_rows();
    if (s_top_row > max) {
        s_top_row = max;
    }
}

static int row_h(int r)
{
    return s_rows[r].n ? CELL_H : HEAD_H;
}

/* The highest top row: the rows from it to the end fill the grid without leaving out any. */
static int total_rows(void)
{
    int h = 0, r = s_nrows;
    while (r > 0 && h + row_h(r - 1) <= s_w[0].r.h) {
        h += row_h(--r);
    }
    return r;
}

/* Rows from the top row that fit in the grid. */
static int visible_rows(void)
{
    int h = 0, n = 0;
    while (s_top_row + n < s_nrows && h + row_h(s_top_row + n) <= s_w[0].r.h) {
        h += row_h(s_top_row + n++);
    }
    if (n > 1 && s_top_row + n < s_nrows && s_rows[s_top_row + n - 1].n == 0) {
        n--; /* a heading goes to the next page with its apps */
    }
    return n;
}

/* The row of icons holding view index i: the last row starting at or before it. (A
 * heading starts where its group's first row does and comes just before it, so the last
 * such row is never a heading.) */
static int row_of(int i)
{
    int lo = 0, hi = s_nrows - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (s_rows[mid].first <= i) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return lo;
}

/* Top-left of view index i's cell; false if its row is not on screen. */
static bool cell_origin(int i, int *x, int *y)
{
    int r = row_of(i);
    if (r < s_top_row) {
        return false;
    }
    int yy = GRID_TOP, vis = visible_rows();
    for (int k = s_top_row; k < r; k++) {
        yy += row_h(k);
    }
    if (r >= s_top_row + vis) {
        return false;
    }
    *x = GRID_X + (i - s_rows[r].first) * CELL_W;
    *y = yy;
    return true;
}

/* Draws t (already translated) need pixels narrower than its width, centred in w from x: a pixel from at most
 * every other letter gap, picked evenly, then a pixel from each space, so a name a little too wide keeps its
 * font and a clear gap to the next cell's name. Returns false, drawing nothing, if t cannot lose that much. */
static bool squeeze_text(const ui_font_t *f, int x, int y, int w, const char *t, int need, ui_color_t c)
{
    int len, spaces = 0, gaps = 0, n = 0;
    for (const char *p = t; utf8_decode(p, -1, &len) != 0; p += len) {
        uint32_t cp = utf8_decode(p, -1, NULL);
        const ui_glyph_t *g = ui_font_glyph(f, cp);
        if (!g) {
            continue;
        }
        if (cp == ' ') {
            spaces++;
        } else if (g->advance > g->width && p[len] != '\0') {
            gaps++;
        }
        n++;
    }
    int from_gaps = need < gaps / 2 ? need : gaps / 2; /* at most every other gap: letters stay apart */
    int from_spaces = need - from_gaps;
    if (n == 0 || from_spaces > spaces) { /* a space keeps all but one pixel: words stay apart */
        return false;
    }
    int tw = ui_text_width(f, t) - need, si = 0, gi = 0;
    x += (w - tw) / 2;
    for (uint32_t cp; (cp = utf8_decode(t, -1, &len)) != 0; t += len) {
        const ui_glyph_t *g = ui_font_glyph(f, cp);
        if (!g) {
            continue;
        }
        ui_glyph_draw(f, g, x, y, c);
        int adv = g->advance;
        if (cp == ' ') {
            adv -= si++ < from_spaces;
        } else if (g->advance > g->width && t[len] != '\0') {
            adv -= (gi + 1) * from_gaps / gaps - gi * from_gaps / gaps; /* evenly: from_gaps of the gaps */
            gi++;
        }
        x += adv;
    }
    return true;
}

static void draw_cell(int index)
{
    int x, y;
    if (index < 0 || index >= s_nview || !cell_origin(index, &x, &y)) {
        return;
    }
    bool sel = index == s_pressed || (phone() && index == s_cursor);
    const os_app_t *app = app_of(s_view[index]);
    ui_rect_t r = ui_rect(x + 1, y + 1, CELL_W - 2, CELL_H - 4);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (sel) {
        ui_fill_round_rect(r, 3, ui_role(UI_ROLE_SELECT_BG));
    }
    int ix = x + (CELL_W - ICON_SIZE) / 2, iy = y + 6;
    if (pkg_draw_icon(app, ix, iy, sel)) {
        /* installed app: its own icon */
    } else if (app->draw_icon) {
        app->draw_icon(ix, iy, sel);
    } else {
        icon_generic(ix, iy, sel);
    }
    const ui_font_t *f = &ui_font_std;
    const char *t = tr_fixed(app->label ? app->label : launcher_app_title(app));
    ui_color_t tc = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int tw = ui_text_width(f, t), ty = y + 42;
    int room = CELL_W - 4; /* a gap between two cells' names wider than a space: "Date Book" and "Expenses" */
    if (tw <= room) {
        ui_text_draw(f, x + (CELL_W - tw) / 2, ty, t, tc);
    } else if (!squeeze_text(f, x, ty, CELL_W, t, tw - room, tc)) {
        ui_text_draw_trunc(f, x - 1, ty, t, CELL_W + 1, tc); /* may touch the gap; the small font or cut short */
    }
}

static void draw_heading(int r, int y)
{
    ui_color_t ink = ui_role(UI_ROLE_TEXT);
    int w = s_w[0].r.w - 4;
    ui_text_draw_trunc(&ui_font_bold, GRID_X + 3, y + 1, launcher_cat_shown(s_rows[r].cat), w,
                       ink);
    ui_fb_hline(GRID_X + 2, y + HEAD_H - 3, w, ink);
}

static void grid_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (s_nview == 0) {
        const char *msg = s_typed[0]                              ? "No matching apps."
                          : s_recent || s_filter == LAUNCHER_RECENT ? "No apps used yet."
                          : s_filter == LAUNCHER_FAVORITES
                              ? "No favorites yet."
                          : s_filter == LAUNCHER_ALL ? "No apps."
                                                     : "No apps in this category.";
        const char *more = s_filter == LAUNCHER_FAVORITES && !s_typed[0] && !s_recent
                               ? "Press and hold an app icon to add it." : "";
        int y = w->r.y + w->r.h / 2 - 12;
        for (int k = 0; k < 2; k++, y += 16) {
            const char *t = k ? more : msg;
            ui_text_draw(&ui_font_std, w->r.x + (w->r.w - ui_text_width(&ui_font_std, t)) / 2, y, t,
                         ui_role(UI_ROLE_TEXT));
        }
        return;
    }
    int y = GRID_TOP, vis = visible_rows();
    for (int r = s_top_row; r < s_top_row + vis; r++) {
        if (s_rows[r].n == 0) {
            draw_heading(r, y);
        } else {
            for (int i = 0; i < s_rows[r].n; i++) {
                draw_cell(s_rows[r].first + i);
            }
        }
        y += row_h(r);
    }
}

static int app_at(int x, int y)
{
    if (x < GRID_X || y < GRID_TOP || x >= GRID_X + COLS * CELL_W) {
        return -1;
    }
    int yy = GRID_TOP, vis = visible_rows();
    for (int r = s_top_row; r < s_top_row + vis; r++) {
        if (y < yy + row_h(r)) {
            int c = (x - GRID_X) / CELL_W;
            return s_rows[r].n && c < s_rows[r].n ? s_rows[r].first + c : -1;
        }
        yy += row_h(r);
    }
    return -1;
}

static bool grid_handle(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    int i = app_at(e->pen.x, e->pen.y);
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_down = s_pressed = i;
        if (i >= 0) {
            draw_cell(i);
        }
        return true;
    case EVT_PEN_MOVE:
        if (s_down >= 0 && (i == s_down) != (s_pressed == s_down)) {
            s_pressed = i == s_down ? i : -1;
            draw_cell(s_down);
        }
        return true;
    case EVT_PEN_UP:
        if (s_down >= 0) {
            s_pressed = -1;
            draw_cell(s_down);
            if (i == s_down) {
                os_switch_app(app_of(s_view[i]));
            }
        }
        s_down = -1;
        return true;
    default:
        return false;
    }
}

static void update_scroll(void)
{
    int vis = visible_rows();
    ui_scroll_set(&s_form, ID_SCROLL, s_top_row, 0, total_rows(), vis > 1 ? vis - 1 : 1);
}

static void set_top_row(int row)
{
    int max = total_rows();
    row = row > max ? max : row;
    row = row < 0 ? 0 : row;
    if (row != s_top_row) {
        s_top_row = row;
        ui_form_draw_widget(&s_form, ID_GRID);
        update_scroll();
    }
}

/* ---- Category popup -------------------------------------------------------------------- */

/* The quick buttons take what they need of the room between the time and the category. */
static void place_panel(void)
{
    int w = launcher_panel_fit(s_w[2].r.x - 3 - PANEL_X);
    w = phone() ? 0 : w; /* its status line has the signs */
    s_w[3].r.w = (int16_t)w;
    s_w[3].flags = w ? UI_F_HOLD : UI_F_HIDDEN;
}

/* Popup rows: All, Favorites, Recent, the categories, Unfiled, Edit Categories... */
#define CAT_ROW 3 /* the first category's */

static void update_cat_popup(void)
{
    int n = CAT_ROW + s_ncats + 2;
    s_cat_items = os_app_alloc((size_t)n * sizeof(*s_cat_items));
    if (!s_cat_items) {
        s_cat_list = (ui_list_t){0};
        return;
    }
    s_cat_items[0] = "All";
    s_cat_items[1] = "Favorites";
    s_cat_items[2] = "Recent";
    for (int i = 0; i < s_ncats; i++) {
        s_cat_items[CAT_ROW + i] = launcher_cat_shown(i);
    }
    s_cat_items[CAT_ROW + s_ncats] = "Unfiled";
    s_cat_items[CAT_ROW + s_ncats + 1] = "Edit Categories...";
    int f = s_typed[0] ? LAUNCHER_ALL : s_recent ? LAUNCHER_RECENT : s_filter;
    int sel = f == LAUNCHER_ALL         ? 0
              : f == LAUNCHER_FAVORITES ? 1
              : f == LAUNCHER_RECENT    ? 2
              : f == LDB_UNFILED        ? CAT_ROW + s_ncats
                                        : CAT_ROW + f;
    s_cat_list = (ui_list_t){.items = s_cat_items, .count = (int16_t)n, .sel = (int16_t)sel};
    snprintf(s_cat_text, sizeof(s_cat_text), "%s", tr_fixed(s_cat_items[sel]));
    /* Right-aligned at the top right, as wide as its text. (Choosing a row points the
     * trigger at that row's text: point it back.) */
    ui_widget_t *w = &s_w[2];
    w->text = s_cat_text;
    int right = ui_app_width() - 2; /* the screen's edge (the bar may be at the left) */
    w->r.w = (int16_t)(ui_text_width(&ui_font_std, s_cat_text) + 14);
    w->r.x = (int16_t)(right - w->r.w);
    place_panel();
}

static void save_view_settings(void)
{
    cfg_set_int("launch.sort", s_sort);
    cfg_set_str("launch.cat", s_filter == LAUNCHER_ALL         ? ""
                              : s_filter == LAUNCHER_FAVORITES ? "*favorites"
                              : s_filter == LAUNCHER_RECENT    ? "*recent"
                              : s_filter == LDB_UNFILED ? "Unfiled"
                                                        : launcher_db_cat_name(s_filter));
}

static void load_view_settings(void)
{
    s_sort = (int)cfg_get_int("launch.sort", LAUNCHER_SORT_AZ);
    if (s_sort < 0 || s_sort >= LAUNCHER_SORT_COUNT) {
        s_sort = LAUNCHER_SORT_AZ;
    }
    const char *c = cfg_get_str("launch.cat", "");
    s_filter = !c[0]                        ? LAUNCHER_ALL
               : !strcmp(c, "*favorites")   ? LAUNCHER_FAVORITES
               : !strcmp(c, "*recent")      ? LAUNCHER_RECENT
               : !strcmp(c, "Unfiled")      ? LDB_UNFILED
               : launcher_db_cat_find(c) >= 0 ? launcher_db_cat_find(c)
                                            : LAUNCHER_ALL;
}

/* A line along the bottom, under the grid. */
static void bottom_line(const char *line)
{
    const ui_font_t *f = &ui_font_std;
    int h = f->line_height + 4, y = ui_app_height() - h;
    ui_fb_fill_rect(0, y, ui_fb_width(), h, ui_role(UI_ROLE_TITLE_BG));
    ui_text_draw(f, 4, ui_text_center_y(f, y, h), line, ui_role(UI_ROLE_TITLE_TEXT));
}

static void draw_all(void)
{
    if (phone()) { /* what is typed goes in the title */
        snprintf(s_title, sizeof(s_title), s_typed[0] ? tr("Apps: %s") : "%s",
                 s_typed[0] ? s_typed : tr("Applications"));
    }
    ui_form_draw(&s_form);
    update_scroll();
    if (s_typed[0] && !phone()) {
        char line[64];
        snprintf(line, sizeof(line), s_nview ? tr("Apps: %s   (Return opens the first)") : tr("Apps: %s"), s_typed);
        bottom_line(line);
    }
}

/* The title row only, laid out again (an app's icon came or went): not the grid, where an icon
 * may be held. */
static void redraw_top(void)
{
    int old = s_w[3].r.w;
    place_panel();
    int w = s_w[3].r.w > old ? s_w[3].r.w : old;
    ui_fb_fill_rect(PANEL_X, 0, w, s_w[3].r.h, ui_role(UI_ROLE_FORM_BG));
    ui_form_draw_widget(&s_form, ID_PANEL);
}

/* Everything again: after a change to the apps, categories, filter or order. */
static void refresh_view(bool draw)
{
    build_view();
    update_cat_popup();
    if (draw) {
        draw_all();
    }
}

/* ---- The quick buttons -------------------------------------------------------------------- */

static int s_panel_down = -1, s_panel_in = -1; /* the button under the pen, and if it still is */

static void panel_draw(ui_widget_t *w)
{
    launcher_panel_draw(w->r, s_panel_in);
}

/* What was switched, for a moment along the bottom. */
static void say(const char *line)
{
    draw_all();
    s_said = line != NULL;
    if (s_said) {
        bottom_line(line);
        os_set_timeout(3000);
    } else {
        refresh_clock(false);
    }
}

static bool panel_handle(ui_widget_t *w, const evt_t *e)
{
    int i = launcher_panel_at(w->r, e->pen.x, e->pen.y);
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_panel_down = s_panel_in = i;
        break;
    case EVT_PEN_MOVE:
        if ((i == s_panel_down) == (s_panel_in == s_panel_down)) {
            return true;
        }
        s_panel_in = i == s_panel_down ? i : -1;
        break;
    case EVT_PEN_UP: {
        bool tapped = i >= 0 && i == s_panel_down;
        s_panel_down = s_panel_in = -1;
        ui_form_draw_widget(&s_form, ID_PANEL);
        if (tapped) {
            say(launcher_panel_tap(i));
        }
        return true;
    }
    default:
        return false;
    }
    ui_form_draw_widget(&s_form, ID_PANEL);
    return true;
}

/* ---- Glance cards (os/glance.h) -------------------------------------------------------- */

/* Shows or takes away the strip, moving the grid. */
static void glance_layout(void)
{
    bool want = glance_on() && glance_count() > 0;
    if (want == s_glance_shown) {
        return;
    }
    int d = want ? GLANCE_H : -GLANCE_H;
    for (int i = 0; i < 2; i++) { /* the grid and its scroll bar */
        s_w[i].r.y = (int16_t)(s_w[i].r.y + d);
        s_w[i].r.h = (int16_t)(s_w[i].r.h - d);
    }
    if (want) {
        s_w[4].flags &= ~UI_F_HIDDEN;
    } else {
        s_w[4].flags |= UI_F_HIDDEN;
    }
    s_glance_shown = want;
    s_glance_first = 0;
}

/* Cards across, and whether the arrows are needed. */
static int glance_cols(int n, bool *pager)
{
    int w = s_w[4].r.w, cols = w / GLANCE_W;
    *pager = n > cols;
    if (*pager) {
        cols = (w - PAGER_W) / GLANCE_W;
    } else if (n > 0) {
        cols = n; /* fewer cards share the width */
    }
    return cols < 1 ? 1 : cols;
}

static ui_rect_t glance_card_rect(int k, int cols, bool pager)
{
    const ui_rect_t *r = &s_w[4].r;
    int cw = (r->w - (pager ? PAGER_W : 0)) / cols;
    return ui_rect(r->x + k * cw, r->y, cw - 2, r->h);
}

static void glance_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    bool pager;
    int n = glance_count(), cols = glance_cols(n, &pager);
    ui_color_t ink = ui_role(UI_ROLE_TEXT), frame = ui_role(UI_ROLE_FRAME);
    for (int k = 0; k < cols && s_glance_first + k < n; k++) {
        pda_glance_t g;
        if (!glance_get(s_glance_first + k, &g)) {
            break;
        }
        ui_rect_t c = glance_card_rect(k, cols, pager);
        bool sel = s_glance_down == s_glance_first + k;
        if (sel) {
            ui_fill_round_rect(c, 4, ui_role(UI_ROLE_SELECT_BG));
        } else {
            ui_draw_round_rect(c, 4, frame);
        }
        ui_color_t t = sel ? ui_role(UI_ROLE_SELECT_TEXT) : ink;
        ui_text_draw_trunc(&ui_font_bold, c.x + 4, c.y + 1, g.name, c.w - 8, t);
        char *line = g.text, *nl = strchr(line, '\n');
        if (nl) {
            *nl = '\0';
        }
        ui_text_draw_trunc(&ui_font_std, c.x + 4, c.y + 15, line, c.w - 8, t);
        if (nl) {
            ui_text_draw_trunc(&ui_font_std, c.x + 4, c.y + 29, nl + 1, c.w - 8, t);
        }
    }
    if (pager) {
        int x = w->r.x + w->r.w - PAGER_W + 3, h = w->r.h / 2;
        if (s_glance_first > 0) { /* only the ways there are */
            ui_draw_arrow_left(x, w->r.y + h / 2 - 4, 8, ink);
        }
        if (s_glance_first + cols < n) {
            ui_draw_arrow_right(x, w->r.y + h + h / 2 - 4, 8, ink);
        }
    }
}

/* The card at x, y; -2 the back arrow, -3 the next one; -1 none. */
static int glance_at(int x, int y)
{
    const ui_rect_t *r = &s_w[4].r;
    if (!ui_rect_contains(r, x, y)) {
        return -1;
    }
    bool pager;
    int n = glance_count(), cols = glance_cols(n, &pager);
    if (pager && x >= r->x + r->w - PAGER_W) {
        return y < r->y + r->h / 2 ? -2 : -3;
    }
    for (int k = 0; k < cols && s_glance_first + k < n; k++) {
        ui_rect_t c = glance_card_rect(k, cols, pager);
        if (ui_rect_contains(&c, x, y)) {
            return s_glance_first + k;
        }
    }
    return -1;
}

static bool glance_handle(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    int i = glance_at(e->pen.x, e->pen.y);
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_glance_down = i;
        break;
    case EVT_PEN_MOVE:
        if (i != s_glance_down && s_glance_down >= 0) {
            s_glance_down = -1; /* slid off: nothing */
        } else {
            return true;
        }
        break;
    case EVT_PEN_UP: {
        int was = s_glance_down;
        s_glance_down = -1;
        if (was >= 0 && was == i) {
            ui_form_draw_widget(&s_form, ID_GLANCE);
            glance_tap(i);
            return true;
        }
        bool pager;
        int n = glance_count(), cols = glance_cols(n, &pager);
        if (was == -2 && i == -2 && s_glance_first > 0) {
            s_glance_first = s_glance_first > cols ? s_glance_first - cols : 0;
        } else if (was == -3 && i == -3 && s_glance_first + cols < n) {
            s_glance_first += cols;
        }
        break;
    }
    default:
        return false;
    }
    ui_form_draw_widget(&s_form, ID_GLANCE);
    return true;
}

/* ---- Clock ----------------------------------------------------------------------------- */

/* Redraws the time in the tab and schedules the next refresh at the minute boundary. */
static void refresh_clock(bool draw)
{
    int64_t now = tz_now();
    launcher_format_time(now, s_title, sizeof(s_title));
    if (phone()) { /* the time is in the status line */
        snprintf(s_title, sizeof(s_title), "%s", tr("Applications"));
    }
    if (safe_on()) { /* os/safe.h: card apps are off until a restart; in place of the time */
        snprintf(s_title, sizeof(s_title), "%s", tr("Safe Mode"));
    }
    if (draw) {
        ui_draw_title(s_title);
        ui_form_draw_widget(&s_form, ID_CAT);
        ui_form_draw_widget(&s_form, ID_PANEL); /* the battery */
    }
    int64_t into = now % 60;
    os_set_timeout((int32_t)((60 - (into < 0 ? into + 60 : into)) * 1000));
}

/* ---- Start ----------------------------------------------------------------------------- */

/* Reads the categories (the card may have changed) and notes newly installed apps. */
static void load_categories(void)
{
    os_app_heap_release(0);
    launcher_db_load(apps_builtin_count + pkg_count());
    int64_t now = recid_now();
    for (int i = 0; i < pkg_count(); i++) {
        launcher_db_touch(pkg_get(i)->info.id, now);
    }
    if (launcher_db_dirty() && launcher_db_writable()) {
        launcher_db_save();
    }
    s_view_mark = os_app_heap_mark();
}

/* A phone: the arrow keys move over the icons, OK opens one. */
static void cursor_to(int i)
{
    int old = s_cursor;
    s_cursor = i < 0 ? 0 : i >= s_nview ? (s_nview ? s_nview - 1 : 0) : i;
    int r = s_nview ? row_of(s_cursor) : 0, top = s_top_row;
    while (r >= s_top_row + visible_rows()) {
        s_top_row++;
    }
    if (r < s_top_row) {
        s_top_row = r > 0 && s_rows[r - 1].n == 0 ? r - 1 : r; /* with its heading */
    }
    if (s_top_row != top) {
        ui_form_draw_widget(&s_form, ID_GRID);
        update_scroll();
    } else if (old != s_cursor) {
        draw_cell(old);
        draw_cell(s_cursor);
    }
}

static bool phone_key(const evt_t *e)
{
    if (e->type == EVT_CHAR && e->key.code == '\n') {
        if (s_nview) {
            os_switch_app(app_of(s_view[s_cursor]));
        }
        return true;
    }
    if (e->type != EVT_KEY_DOWN) {
        return false;
    }
    int r = s_nview ? row_of(s_cursor) : 0, col = s_nview ? s_cursor - s_rows[r].first : 0;
    switch (e->key.code) {
    case KEY_LEFT:
        cursor_to(s_cursor - 1);
        return true;
    case KEY_RIGHT:
        cursor_to(s_cursor + 1);
        return true;
    case KEY_UP:
    case KEY_DOWN: {
        int d = e->key.code == KEY_UP ? -1 : 1, to = r + d;
        while (to >= 0 && to < s_nrows && s_rows[to].n == 0) {
            to += d;
        }
        if (s_nview && to >= 0 && to < s_nrows) {
            cursor_to(s_rows[to].first + (col < s_rows[to].n ? col : s_rows[to].n - 1));
        }
        return true;
    }
    case KEY_OK: /* held */
        if (s_nview) {
            int x, y;
            if (cell_origin(s_cursor, &x, &y)) {
                ui_form_set_hold_point(x + CELL_W / 2, y + CELL_H / 2);
            }
            if (launcher_app_options(app_of(s_view[s_cursor]))) {
                os_app_heap_release(s_view_mark);
                refresh_view(true);
                cursor_to(s_cursor);
            }
        }
        return true;
    case KEY_BACK: /* the right soft key, and Back: a letter typed here, else Find */
        if (s_typed[0]) {
            evt_post_char('\b');
        } else {
            evt_post_key_cooked(KEY_FIND);
        }
        return true;
    default:
        return false;
    }
}

static void launcher_start(void)
{
    if (phone()) { /* no quick buttons: their place in the status line (ui/phonebar.h) */
        s_phone_menus[0].count = torch_present() ? 4 : 3;
        s_phone_items[3].label = torch_on() ? "Flashlight Off" : "Flashlight On";
        s_form.menu = &s_phone_menubar;
        keypad_want_letters(true); /* they find an app */
        ui_phonebar_set_names("Menu", "Open", "Find");
        if (!s_form.laid_h) {
            s_w[0].r.h = s_w[1].r.h = DESIGN_ROWS * DESIGN_CELL_H + 18; /* to the soft keys */
        }
    }
    s_said = s_recent = false;
    s_typed[0] = '\0';
    ui_form_layout(&s_form); /* COLS and ROWS come from the grid size */
    s_panel_down = s_panel_in = -1;
    pkg_refresh(); /* a card inserted, removed, or changed by a sync */
    glance_layout(); /* after: only installed apps' cards count */
    s_glance_down = -1;
    launcher_sys_icons(true);
    load_categories();
    load_view_settings();
    s_pressed = s_down = -1;
    refresh_view(false);
    s_scroll.value = (int16_t)s_top_row;
    refresh_clock(false);
    draw_all();
}

/* The apps for the Category dialog: all of them, by name. */
static int all_apps_by_name(const os_app_t ***out)
{
    const os_app_t **apps = os_app_alloc((size_t)(s_all ? s_all : 1) * sizeof(*apps));
    if (!apps) {
        return -1;
    }
    for (int k = 0; k < s_all; k++) {
        apps[k] = app_of(k);
    }
    /* Insertion by name (a few thousand at most, done once per dialog). */
    for (int i = 1; i < s_all; i++) {
        const os_app_t *t = apps[i];
        int j = i - 1;
        while (j >= 0 && launcher_strcmp_ci(launcher_app_title(apps[j]), launcher_app_title(t)) > 0) {
            apps[j + 1] = apps[j];
            j--;
        }
        apps[j + 1] = t;
    }
    *out = apps;
    return s_all;
}

static void do_command(int cmd)
{
    switch (cmd) {
    case CMD_DELETE:
        if (launcher_delete_app()) {
            refresh_view(true);
        }
        break;
    case CMD_CATEGORY: {
        os_app_heap_release(s_view_mark);
        const os_app_t **apps;
        int n = all_apps_by_name(&apps);
        if (n >= 0) {
            launcher_assign_categories(apps, n);
        }
        refresh_view(true);
        break;
    }
    case CMD_SORT: {
        int s = launcher_choose_sort(s_sort);
        if (s >= 0 && s != s_sort) {
            s_sort = s;
            s_top_row = 0;
            save_view_settings();
        }
        refresh_view(true);
        break;
    }
    case CMD_EDIT_CATS:
        os_app_heap_release(s_view_mark);
        launcher_edit_categories(&s_filter); /* follows the shown category if it moves */
        save_view_settings();
        refresh_view(true);
        break;
    case CMD_PANEL:
        launcher_panel_choose(); /* EVT_REDRAW follows */
        break;
    case CMD_TORCH:
        torch_toggle();
        s_phone_items[3].label = torch_on() ? "Flashlight Off" : "Flashlight On";
        ui_toast(torch_on() ? tr("Flashlight on") : tr("Flashlight off"), NULL, 0);
        break;
    case CMD_SHOW: {
        int v = ui_choose("Show", s_cat_items, s_cat_list.count, s_cat_list.sel);
        if (v >= 0) {
            evt_post_ctl(EVT_POPUP_SELECT, ID_CAT, v);
        }
        break;
    }
    default:
        break;
    }
}

/* A letter typed or written: the apps it begins a word of. False if it isn't for this. */
static bool typed(uint16_t ch)
{
    size_t n = strlen(s_typed);
    if (ch == '\n' && n) {
        if (s_nview) {
            os_switch_app(app_of(s_view[0]));
        }
        return true;
    }
    if (ch == '\b' && n) {
        do {
            s_typed[--n] = '\0';
        } while (n && (s_typed[n] & 0xc0) == 0x80); /* a whole character */
    } else if (ch > ' ' && ch != 0x7f && ch != EVT_CH_TAB && ch != EVT_CH_BACKTAB && n + 4 < sizeof(s_typed)) {
        char u[4];
        int len = utf8_encode(ch, u);
        memcpy(&s_typed[n], u, (size_t)len);
        s_typed[n + (size_t)len] = '\0';
    } else if (ch == ' ' && n && n + 4 < sizeof(s_typed)) {
        strcat(s_typed, " ");
    } else {
        return n && ch == ' ';
    }
    s_top_row = 0;
    refresh_view(true);
    return true;
}

static void launcher_handle(const evt_t *e)
{
    /* The card can come or go while the launcher is open: its apps come and go with it. */
    if (e->type != EVT_PEN_MOVE && e->type != EVT_REDRAW && pkg_refresh()) {
        load_categories();
        load_view_settings();
        refresh_view(true);
    }
    if (e->type == EVT_NOTIFY || e->type == EVT_WIFI || e->type == EVT_BT || e->type == EVT_POWER ||
        e->type == EVT_RADIO) {
        /* a switch turned elsewhere, the radios' news; new mail or texts */
        if (launcher_sys_icons(e->type == EVT_NOTIFY)) {
            redraw_top();
        } else {
            ui_form_draw_widget(&s_form, ID_PANEL);
        }
        return;
    }
    if (e->type == EVT_FEATURE) { /* a module brought or took a button */
        refresh_view(true);
        return;
    }
    if (e->type == EVT_NIL && s_said) {
        s_said = false;
        draw_all();
    }
    if (e->type == EVT_NIL) {
        if (launcher_sys_icons(false)) { /* a timer's minutes, a recording ended */
            redraw_top();
        }
        refresh_clock(true);
        ui_form_handle(&s_form, e); /* an icon held: its options when the time is up */
        return;
    }
    if (e->type == EVT_REDRAW) {
        place_panel();
        draw_all();
        return;
    }
    if (phone() && phone_key(e)) {
        return;
    }
    if (e->type == EVT_CHAR) {
        s_cursor = 0; /* typing starts at the first app again */
    }
    if (e->type == EVT_CHAR && typed(e->key.code)) {
        if (phone()) {
            ui_phonebar_set_names("Menu", "Open", s_typed[0] ? "Clear" : "Find");
        }
        return;
    }
    if (e->type == EVT_KEY_DOWN && e->key.code == KEY_HOME) {
        /* Home here: everything typed away, else the apps used last, and back. */
        s_recent = !phone() && !s_typed[0] && !s_recent && s_filter != LAUNCHER_RECENT;
        s_typed[0] = '\0';
        s_top_row = s_cursor = 0;
        if (phone()) {
            ui_phonebar_set_names("Menu", "Open", "Find");
        }
        refresh_view(true);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_ROW_HOLD && e->ctl.id == ID_PANEL) {
        int i = s_panel_down;
        if (i >= 0 && i == s_panel_in) { /* stays dark while its menu is open */
            const char *line = launcher_panel_hold(i);
            s_panel_down = s_panel_in = -1;
            say(line);
        }
        s_panel_down = s_panel_in = -1;
    } else if (e->type == EVT_ROW_HOLD && e->ctl.id == ID_GRID) {
        int hx, hy;
        ui_form_hold_point(&hx, &hy);
        int i = app_at(hx, hy);
        s_down = -1;
        if (i < 0 || i != s_pressed) {
            s_pressed = -1;
            ui_form_draw_widget(&s_form, ID_GRID);
            return;
        }
        draw_cell(i); /* stays chosen while the menu is open */
        bool changed = launcher_app_options(app_of(s_view[i]));
        s_pressed = -1;
        if (changed) {
            os_app_heap_release(s_view_mark);
            refresh_view(true);
        } else {
            draw_cell(i);
        }
    } else if (e->type == EVT_MENU) {
        do_command(e->ctl.id);
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_CAT) {
        int v = e->ctl.value;
        s_recent = false;
        s_typed[0] = '\0';
        if (v == CAT_ROW + s_ncats + 1) {
            do_command(CMD_EDIT_CATS);
            return;
        }
        s_cursor = 0;
        s_filter = v == 0                   ? LAUNCHER_ALL
                   : v == 1                 ? LAUNCHER_FAVORITES
                   : v == 2                 ? LAUNCHER_RECENT
                   : v == CAT_ROW + s_ncats ? LDB_UNFILED
                                            : v - CAT_ROW;
        s_top_row = 0;
        save_view_settings();
        refresh_view(true);
    } else if (e->type == EVT_SCL_CHANGED) {
        set_top_row(e->ctl.value);
    } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
        int step = visible_rows() - 1;
        step = step < 1 ? 1 : step;
        set_top_row(s_top_row + (e->key.code == KEY_UP ? -step : step));
    }
}

const os_app_t launcher_app = {
    .name = "launcher",
    .title = "Applications",
    .start = launcher_start,
    .handle = launcher_handle,
    .flags = OS_APP_HIDDEN,
};
