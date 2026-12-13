/*
 * sketch — Sketch Pad: freehand drawings with the stylus, one PNG per sketch on the card
 * (sketch_db.h).
 *
 * The list shows sketches by the time they were started; tap one to open it, New to start
 * one. The edit screen is a 240x200 canvas: Fine or Bold pen, the eraser, and (in color
 * mode) the ink color. Sketches save themselves a few seconds after the pen lifts, on
 * Done, and when the app stops; a blank sketch is not kept.
 */
#include "apps/sketch/sketch.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/sketch/sketch_db.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "pda.h"

#define TAG         "sketch"
#define AUTOSAVE_MS 3000
#define STROKE_MS   30000 /* no save in the middle of a stroke, unless it is this long */
#define CANVAS_Y    17
/* Where the canvas widget is now (centred when the app area is bigger than the picture). */
#define CANVAS_X    (s_edit_w[0].r.x)
#define CANVAS_TOP  (s_edit_w[0].r.y)

enum { CMD_NEW = 1, CMD_CLEAR, CMD_DELETE, CMD_ABOUT };

static const ui_menu_item_t s_opt_items[] = {{CMD_ABOUT, "About Sketch Pad", 0}};

/* ---- List ------------------------------------------------------------------------------ */

enum { ID_TABLE = 1, ID_TABLE_SCROLL, ID_NEW };

#define ROW_H     16
#define LIST_Y    20
#define LIST_ROWS 12

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);

static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;

static ui_widget_t s_list_w[] = {
    {ID_TABLE, UI_TABLE, 0, {0, LIST_Y, 228, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_NEW, UI_BUTTON, 0, {4, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
};

static const ui_menu_item_t s_list_items[] = {{CMD_NEW, "New Sketch", 'N'}};
static const ui_menu_t s_list_menus[] = {{"Record", s_list_items, 1}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 2};

static ui_form_t s_list_form = {
    .title = "Sketch Pad",
    .widgets = s_list_w,
    .count = 3,
    .menu = &s_list_menubar,
    .draw = list_draw,
};

/* ---- Edit ------------------------------------------------------------------------------ */

enum { ID_CANVAS = 1, ID_DONE, ID_FINE, ID_BOLD, ID_ERASE, ID_INK };

static void canvas_draw(ui_widget_t *w);
static bool canvas_handle(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_canvas = {canvas_draw, canvas_handle};

static const char *const s_ink_items[] = {"Black", "Red", "Blue", "Green"};
static const ui_color_t s_inks[] = {UI_BLACK, UI_RED, UI_BLUE, UI_GREEN};
static ui_list_t s_ink_list = {s_ink_items, 4, 0, 0, NULL};
static char s_title[24];

static ui_widget_t s_edit_w[] = {
    {ID_CANVAS, UI_GADGET, 0, {0, CANVAS_Y, SKETCH_W, SKETCH_H}, NULL, NULL, 0, &s_canvas,
     UI_A_HCENTER | UI_A_VCENTER}, /* the picture's size is fixed (its file format) */
    {ID_DONE, UI_BUTTON, 0, {4, 221, 44, 17}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_FINE, UI_PUSH, UI_F_ON, {54, 221, 36, 17}, "Fine", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_BOLD, UI_PUSH, 0, {89, 221, 36, 17}, "Bold", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_ERASE, UI_PUSH, 0, {124, 221, 42, 17}, "Erase", NULL, 1, NULL, UI_A_BOTTOM},
    {ID_INK, UI_POPUP, 0, {172, 222, 64, 16}, "Black", NULL, 0, &s_ink_list, UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_edit_items[] = {
    {CMD_NEW, "New Sketch", 'N'},
    {CMD_CLEAR, "Clear Sketch...", 'C'},
    {CMD_DELETE, "Delete Sketch...", 'D'},
};
static const ui_menu_t s_edit_menus[] = {{"Record", s_edit_items, 3}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_edit_menubar = {s_edit_menus, 2};

static void edit_draw(ui_form_t *f);

static ui_form_t s_edit_form = {
    .title = s_title,
    .widgets = s_edit_w,
    .count = (int)(sizeof(s_edit_w) / sizeof(s_edit_w[0])),
    .menu = &s_edit_menubar,
    .draw = edit_draw,
};

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_form;
static uint8_t *s_pix; /* SKETCH_BYTES on the app heap */
static int s_cur = -1; /* sketch on the canvas, -1 = new, not saved yet */
static bool s_dirty;
static int s_lx = -1, s_ly; /* last pen point on the canvas, -1 = none */

/* ---- Canvas ---------------------------------------------------------------------------- */

/* Pixels x0..x1 of one row, in the picture and on the screen. */
static void span(int x0, int x1, int y, ui_color_t c)
{
    uint8_t *row = &s_pix[y * (SKETCH_W / 2)];
    int x = x0;
    if (x & 1) {
        row[x / 2] = (uint8_t)((row[x / 2] & 0xf0) | c);
        x++;
    }
    int pairs = (x1 + 1 - x) / 2;
    if (pairs > 0) {
        memset(&row[x / 2], c << 4 | c, (size_t)pairs);
        x += 2 * pairs;
    }
    if (x <= x1) {
        row[x / 2] = (uint8_t)((row[x / 2] & 0x0f) | c << 4);
    }
    ui_fb_fill_rect(CANVAS_X + x0, CANVAS_TOP + y, x1 - x0 + 1, 1, c);
}

/* A brush: for each of its rows, the pixels it covers left and right of the pen's point. */
typedef struct {
    int8_t top, rows; /* the first row, from the pen's point */
    int8_t lo[10], hi[10];
} brush_t;

static const brush_t s_fine = {0, 2, {0, 0}, {1, 1}};
static const brush_t s_bold = {-2, 5, {-1, -2, -2, -2, -1}, {1, 2, 2, 2, 1}}; /* a disc */
static const brush_t s_eraser = {
    -5, 10, {-5, -5, -5, -5, -5, -5, -5, -5, -5, -5}, {4, 4, 4, 4, 4, 4, 4, 4, 4, 4}};

/* Draws from the last point to this one. The brush overlaps itself at every step of the
 * line, so the line's extent is worked out first and each row filled once. */
static void stroke_to(int x, int y)
{
    const brush_t *br = &s_fine;
    ui_color_t c = UI_WHITE;
    if (s_edit_w[4].flags & UI_F_ON) {
        br = &s_eraser;
    } else {
        c = ui_color_mode() ? s_inks[s_ink_list.sel < 0 ? 0 : s_ink_list.sel] : UI_BLACK;
        if (s_edit_w[3].flags & UI_F_ON) {
            br = &s_bold;
        }
    }
    int cx = s_lx < 0 ? x : s_lx, cy = s_lx < 0 ? y : s_ly;
    int y0 = (cy < y ? cy : y) + br->top, y1 = (cy > y ? cy : y) + br->top + br->rows - 1;
    y0 = y0 < 0 ? 0 : y0;
    y1 = y1 >= SKETCH_H ? SKETCH_H - 1 : y1;
    uint8_t lo[SKETCH_H], hi[SKETCH_H]; /* columns covered so far; SKETCH_W < 256 */
    memset(&lo[y0], 0xff, (size_t)(y1 - y0 + 1));
    memset(&hi[y0], 0, (size_t)(y1 - y0 + 1));
    /* Bresenham from the last point. */
    int dx = x > cx ? x - cx : cx - x, sx = cx < x ? 1 : -1;
    int dy = y > cy ? cy - y : y - cy, sy = cy < y ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        for (int i = 0, ry = cy + br->top; i < br->rows; i++, ry++) {
            if (ry < 0 || ry >= SKETCH_H) {
                continue;
            }
            int a = cx + br->lo[i], b = cx + br->hi[i];
            a = a < 0 ? 0 : a;
            b = b >= SKETCH_W ? SKETCH_W - 1 : b;
            lo[ry] = a < lo[ry] ? (uint8_t)a : lo[ry];
            hi[ry] = b > hi[ry] ? (uint8_t)b : hi[ry];
        }
        if (cx == x && cy == y) {
            break;
        }
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            cx += sx;
        }
        if (e2 <= dx) {
            err += dx;
            cy += sy;
        }
    }
    for (int r = y0; r <= y1; r++) {
        if (lo[r] <= hi[r]) {
            span(lo[r], hi[r], r, c);
        }
    }
    s_lx = x;
    s_ly = y;
}

static void canvas_draw(ui_widget_t *w)
{
    (void)w;
    uint8_t row[SKETCH_W];
    const uint8_t *p = s_pix;
    for (int y = 0; y < SKETCH_H; y++) {
        for (int x = 0; x < SKETCH_W; x += 2, p++) {
            row[x] = *p >> 4;
            row[x + 1] = *p & 0x0f;
        }
        ui_fb_pixels_row(CANVAS_X, CANVAS_TOP + y, SKETCH_W, row);
    }
}

static bool canvas_handle(ui_widget_t *w, const evt_t *e)
{
    if (e->type != EVT_PEN_DOWN && e->type != EVT_PEN_MOVE && e->type != EVT_PEN_UP) {
        return false;
    }
    int x = e->pen.x - w->r.x, y = e->pen.y - w->r.y;
    if (e->type == EVT_PEN_DOWN) {
        s_lx = -1;
        if (s_dirty) {
            os_set_timeout(STROKE_MS); /* a save now would hold the line up */
        }
    }
    if (x >= 0 && y >= 0 && x < SKETCH_W && y < SKETCH_H) {
        stroke_to(x, y);
        s_dirty = true;
    }
    if (e->type == EVT_PEN_UP) {
        s_lx = -1;
        os_set_timeout(AUTOSAVE_MS);
    }
    return true;
}

static void edit_draw(ui_form_t *f)
{
    (void)f;
    if (CANVAS_X == 0) { /* the canvas fills the width: a line below it */
        ui_fb_hline(0, CANVAS_TOP + SKETCH_H, SKETCH_W, ui_role(UI_ROLE_FRAME));
    } else { /* centred in a bigger app area: a frame around it */
        ui_fb_rect(CANVAS_X - 1, CANVAS_TOP - 1, SKETCH_W + 2, SKETCH_H + 2, ui_role(UI_ROLE_FRAME));
    }
}

/* ---- List ------------------------------------------------------------------------------ */

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_std;
    char num[16];
    snprintf(num, sizeof(num), "%d.", row + 1);
    int ty = ui_text_center_y(f, r.y, r.h);
    ui_text_draw(f, r.x + 26 - ui_text_width(f, num), ty, num, fg);
    ui_text_draw_trunc(f, r.x + 30, ty, sketch_db_label(row), r.w - 32, fg);
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (sketch_db_count() == 0) {
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER), "No sketches yet.",
                              ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 120, 240, 11), UI_A_WIDE | UI_A_VCENTER), "Tap New to draw one.",
                              ui_role(UI_ROLE_TEXT));
    }
}

static void show_list(int select)
{
    s_form = &s_list_form;
    s_table.rows = (int16_t)sketch_db_count();
    s_table.sel = -1;
    if (select >= 0 && (select < s_table.top || select >= s_table.top + LIST_ROWS)) {
        s_table.top = (int16_t)(select - LIST_ROWS / 2);
    }
    int max_top = s_table.rows - LIST_ROWS;
    s_table.top = (int16_t)(s_table.top > max_top ? max_top : s_table.top);
    s_table.top = (int16_t)(s_table.top < 0 ? 0 : s_table.top);
    ui_form_draw(&s_list_form);
    ui_form_sync_scrollbars(&s_list_form);
}

/* ---- Edit ------------------------------------------------------------------------------ */

static void set_title(void)
{
    if (s_cur < 0) {
        snprintf(s_title, sizeof(s_title), "New Sketch");
    } else {
        snprintf(s_title, sizeof(s_title), "Sketch %d of %d", s_cur + 1, sketch_db_count());
    }
}

static void show_edit(int index)
{
    memset(s_pix, UI_WHITE << 4 | UI_WHITE, SKETCH_BYTES);
    if (index >= 0) {
        int rc = sketch_db_read(index, s_pix);
        if (rc < 0) {
            ui_alert(UI_ALERT_ERROR, "Sketch Pad",
                     rc == SKETCH_E_FORMAT
                         ? "This picture was saved by another program and cannot be opened "
                           "here. It is kept on the card as it is."
                         : "This sketch could not be read.",
                     "OK");
            show_list(index);
            return;
        }
    }
    s_cur = index;
    s_dirty = false;
    s_lx = -1;
    s_form = &s_edit_form;
    s_edit_w[2].flags = UI_F_ON; /* each sketch starts with the fine pen */
    s_edit_w[3].flags = s_edit_w[4].flags = 0;
    s_edit_w[5].flags = ui_color_mode() ? 0 : UI_F_HIDDEN; /* one ink in mono mode */
    set_title();
    ui_form_draw(&s_edit_form);
}

/* Saves the sketch on the canvas. Returns its index afterwards (-1 if none). */
static int save_current(void)
{
    if (s_form != &s_edit_form || !s_dirty) {
        return s_cur;
    }
    int rc = sketch_db_save(s_cur, s_pix);
    if (rc < -1) {
        ui_alert(UI_ALERT_ERROR, "Sketch Pad", "The sketch could not be saved. The card may be full.",
                 "OK");
        return s_cur;
    }
    s_dirty = false;
    s_cur = rc;
    return rc;
}

static void new_sketch(void)
{
    save_current();
    show_edit(-1);
}

static void clear_sketch(void)
{
    if (ui_alert(UI_ALERT_CONFIRM, "Clear Sketch", "Erase the whole sketch?", "OK|Cancel") != 0) {
        return;
    }
    memset(s_pix, UI_WHITE << 4 | UI_WHITE, SKETCH_BYTES);
    s_dirty = true;
    ui_form_draw_widget(&s_edit_form, ID_CANVAS);
}

static void delete_sketch(void)
{
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Sketch", "Delete this sketch?", "OK|Cancel") != 0) {
        return;
    }
    int at = s_cur;
    if (s_cur >= 0 && !trash_sketch(s_cur) && !trash_gone_for_good()) {
        return;
    }
    if (s_cur >= 0 && sketch_db_delete(s_cur) < 0) {
        ui_alert(UI_ALERT_ERROR, "Sketch Pad", "The sketch could not be deleted.", "OK");
        return;
    }
    s_dirty = false;
    s_cur = -1;
    show_list(at < sketch_db_count() ? at : sketch_db_count() - 1);
}

/* ---- App ------------------------------------------------------------------------------- */

static void sketch_start(void)
{
    s_pix = os_app_alloc(SKETCH_BYTES);
    s_form = &s_list_form;
    if (!s_pix || !sketch_db_init()) {
        ui_alert(UI_ALERT_ERROR, "Sketch Pad", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    sketch_db_load();
    s_table.top = 0;
    show_list(-1);
}

static void sketch_stop(void)
{
    if (s_pix) {
        save_current();
    }
}

static void sketch_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        ui_form_sync_scrollbars(s_form);
        return;
    }
    if (ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_NEW:
            new_sketch();
            break;
        case CMD_CLEAR:
            clear_sketch();
            break;
        case CMD_DELETE:
            delete_sketch();
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "Sketch Pad",
                     "Each sketch is a picture (PNG) in PDA/sketches on the card. Sketches "
                     "save themselves.",
                     "OK");
            break;
        }
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT) {
            show_edit(e->ctl.value);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            new_sketch();
        }
        return;
    }
    if (e->type == EVT_NIL && s_dirty) {
        int before = s_cur;
        save_current();
        if (s_cur != before) {
            set_title(); /* "New Sketch" becomes "Sketch n of m" */
            ui_draw_title(s_title);
        }
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
        show_list(save_current());
    }
}

const os_app_t sketch_app = {
    .name = "sketch",
    .title = "Sketch Pad",
    .label = "Sketch",
    .start = sketch_start,
    .handle = sketch_handle,
    .stop = sketch_stop,
    .draw_icon = icon_sketch,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_CREATIVE,
};
