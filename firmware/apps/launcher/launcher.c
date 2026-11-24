/*
 * launcher — the home screen. Four columns of icons with their names; tap one to open
 * the app. The title tab shows the time. Up/down buttons or the scroll bar page through
 * the grid when there are more than twelve apps.
 */
#include "apps/launcher/launcher.h"

#include <stdio.h>

#include "apps/apps.h"
#include "apps/icons.h"
#include "hal.h"
#include "os/pkg.h"
#include "os/tz.h"
#include "ui/form.h"

/* Designed as 4 x 3 cells of 57 x 66 in the 240 x 240 app area; a bigger area fits more
 * cells (at least that size each) and shares out the spare pixels. */
#define DESIGN_COLS 4
#define DESIGN_ROWS 3
#define MIN_CELL_W  57
#define MIN_CELL_H  66
#define GRID_X      1
#define GRID_Y      22
#define COLS        (s_w[0].r.w / MIN_CELL_W)
#define ROWS        (s_w[0].r.h / MIN_CELL_H)
#define CELL_W      (s_w[0].r.w / COLS)
#define CELL_H      (s_w[0].r.h / ROWS)

enum { ID_GRID = 1, ID_SCROLL };
enum { CMD_DELETE = 1 };

static int s_builtin;  /* visible built-in apps */
static int s_count;    /* those plus the installed apps */
static int s_top_row;
static int s_pressed = -1; /* app index under the pen */
static int s_down = -1;    /* app index the pen went down on */
static char s_title[16];

static void grid_draw(ui_widget_t *w);

/* App `index` of the grid: the visible built-in apps in their order, then installed apps
 * by name (collect_apps() counts them). */
static const os_app_t *grid_app(int index)
{
    if (index >= s_builtin) {
        return &pkg_get(index - s_builtin)->app;
    }
    for (int i = 0; i < apps_builtin_count; i++) {
        if (!(apps_builtin[i]->flags & OS_APP_HIDDEN) && index-- == 0) {
            return apps_builtin[i];
        }
    }
    return NULL;
}
static bool grid_handle(ui_widget_t *w, const evt_t *e);

static ui_gadget_t s_grid = {grid_draw, grid_handle};
static ui_scroll_t s_scroll;

static ui_widget_t s_w[] = {
    {ID_GRID, UI_GADGET, 0, {GRID_X, GRID_Y, DESIGN_COLS * MIN_CELL_W, DESIGN_ROWS * MIN_CELL_H},
     NULL, NULL, 0, &s_grid, UI_A_FILL},
    {ID_SCROLL, UI_SCROLL, 0, {230, GRID_Y, 10, DESIGN_ROWS * MIN_CELL_H}, NULL, NULL, 0, &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
};

static const ui_menu_item_t s_app_items[] = {
    {CMD_DELETE, "Delete App...", 'D'},
};
static const ui_menu_t s_menus[] = {{"App", s_app_items, 1}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {.title = s_title, .widgets = s_w, .count = 2, .menu = &s_menubar};

void launcher_format_time(int64_t secs, char *out, int size)
{
    int64_t day = secs % 86400;
    if (day < 0) {
        day += 86400;
    }
    int h = (int)(day / 3600), m = (int)(day / 60 % 60);
    int h12 = h % 12 == 0 ? 12 : h % 12;
    snprintf(out, (size_t)size, "%d:%02d %s", h12, m, h < 12 ? "am" : "pm");
}

static void cell_origin(int index, int *x, int *y)
{
    int slot = index - s_top_row * COLS;
    *x = GRID_X + (slot % COLS) * CELL_W;
    *y = GRID_Y + (slot / COLS) * CELL_H;
}

static void draw_cell(int index)
{
    int x, y;
    cell_origin(index, &x, &y);
    bool sel = index == s_pressed;
    const os_app_t *app = grid_app(index);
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
    const char *t = app->label ? app->label : (app->title ? app->title : app->name);
    int tw = ui_text_width(f, t);
    int maxw = CELL_W + 1; /* may touch the gap between cells */
    int tx = tw > maxw ? x - 1 : x + (CELL_W - tw) / 2;
    ui_text_draw_trunc(f, tx, y + 42, t, maxw, ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
}

static void grid_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int first = s_top_row * COLS;
    for (int i = first; i < s_count && i < first + COLS * ROWS; i++) {
        draw_cell(i);
    }
}

static int app_at(int x, int y)
{
    if (x < GRID_X || y < GRID_Y || x >= GRID_X + COLS * CELL_W || y >= GRID_Y + ROWS * CELL_H) {
        return -1;
    }
    int i = (s_top_row + (y - GRID_Y) / CELL_H) * COLS + (x - GRID_X) / CELL_W;
    return i < s_count ? i : -1;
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
                os_switch_app(grid_app(i));
            }
        }
        s_down = -1;
        return true;
    default:
        return false;
    }
}

static int total_rows(void)
{
    return (s_count + COLS - 1) / COLS;
}

static void update_scroll(void)
{
    int max = total_rows() - ROWS;
    ui_scroll_set(&s_form, ID_SCROLL, s_top_row, 0, max > 0 ? max : 0, ROWS - 1);
}

static void set_top_row(int row)
{
    int max = total_rows() - ROWS;
    row = row > max ? max : row;
    row = row < 0 ? 0 : row;
    if (row != s_top_row) {
        s_top_row = row;
        ui_form_draw_widget(&s_form, ID_GRID);
        update_scroll();
    }
}

/* Redraws the time in the tab and schedules the next refresh at the minute boundary. */
static void refresh_clock(bool draw)
{
    int64_t now = tz_now();
    launcher_format_time(now, s_title, sizeof(s_title));
    if (draw) {
        ui_draw_title(s_title);
    }
    int64_t into = now % 60;
    os_set_timeout((int32_t)((60 - (into < 0 ? into + 60 : into)) * 1000));
}

/* Built-in apps in their fixed order, then installed apps by name. */
static void collect_apps(void)
{
    s_builtin = 0;
    for (int i = 0; i < apps_builtin_count; i++) {
        s_builtin += !(apps_builtin[i]->flags & OS_APP_HIDDEN);
    }
    s_count = s_builtin + pkg_count();
    int max = total_rows() - ROWS;
    if (s_top_row > (max > 0 ? max : 0)) {
        s_top_row = max > 0 ? max : 0;
    }
}

static void launcher_start(void)
{
    ui_form_layout(&s_form); /* COLS and ROWS come from the grid size */
    pkg_refresh(); /* a card inserted, removed, or changed by a sync */
    collect_apps();
    s_pressed = s_down = -1;
    s_scroll.value = (int16_t)s_top_row;
    refresh_clock(false);
    ui_form_draw(&s_form);
    update_scroll();
}

static void launcher_handle(const evt_t *e)
{
    /* The card can come or go while the launcher is open: its apps come and go with it. */
    if (e->type != EVT_PEN_MOVE && e->type != EVT_REDRAW && pkg_refresh()) {
        collect_apps();
        ui_form_draw(&s_form);
        update_scroll();
    }
    if (e->type == EVT_NIL) {
        refresh_clock(true);
        return;
    }
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        update_scroll();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        if (e->ctl.id == CMD_DELETE && launcher_delete_app()) {
            collect_apps();
            ui_form_draw(&s_form);
            update_scroll();
        }
    } else if (e->type == EVT_SCL_CHANGED) {
        set_top_row(e->ctl.value);
    } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
        set_top_row(s_top_row + (e->key.code == KEY_UP ? -(ROWS - 1) : ROWS - 1));
    }
}

const os_app_t launcher_app = {
    .name = "launcher",
    .title = "Applications",
    .start = launcher_start,
    .handle = launcher_handle,
    .flags = OS_APP_HIDDEN,
};
