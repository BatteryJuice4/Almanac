/*
 * tiles.c — a grid of tiles (tiles.h).
 */
#include "ui/tiles.h"

#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/form_more.h"
#include "ui/theme.h"

#define GAP 3    /* between tiles */
#define FAR_PX 5 /* the pen moved this far: a drag, not a tap */
#define BAR_W 3  /* the scroll mark at the right */

static void draw(ui_widget_t *w);
static bool handle(ui_widget_t *w, const evt_t *e);
static bool spot(ui_widget_t *w, int i, ui_rect_t *r);

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

int ui_tiles_row_h(void)
{
    return ui_font_bold.line_height + ui_font_small.line_height + 8;
}

void ui_tiles_init(ui_tiles_t *t, ui_tile_t *tiles, int cols)
{
    *t = (ui_tiles_t){.gadget = {.draw = draw, .handle = handle, .spot = spot},
                      .tiles = tiles,
                      .cols = (int8_t)clampi(cols, 1, 4),
                      .down = -1};
}

/* ---- Geometry ---- */

static int rows(const ui_tiles_t *t)
{
    return (t->n + t->cols - 1) / t->cols;
}

static int max_top(const ui_tiles_t *t, const ui_widget_t *w)
{
    int m = rows(t) * (ui_tiles_row_h() + GAP) - GAP - w->r.h;
    return m > 0 ? m : 0;
}

static int tile_w(const ui_tiles_t *t, const ui_widget_t *w)
{
    int room = w->r.w - (max_top(t, w) > 0 ? BAR_W + 1 : 0);
    return (room - GAP * (t->cols - 1)) / t->cols;
}

static ui_rect_t tile_rect(const ui_tiles_t *t, const ui_widget_t *w, int i)
{
    int tw = tile_w(t, w), th = ui_tiles_row_h();
    return ui_rect(w->r.x + (i % t->cols) * (tw + GAP), w->r.y - t->top + (i / t->cols) * (th + GAP), tw, th);
}

static int tile_at(const ui_tiles_t *t, const ui_widget_t *w, int x, int y)
{
    for (int i = 0; i < t->n; i++) {
        ui_rect_t r = tile_rect(t, w, i);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h && y >= w->r.y && y < w->r.y + w->r.h) {
            return i;
        }
    }
    return -1;
}

void ui_tiles_reveal(ui_tiles_t *t, const ui_widget_t *w, int tile)
{
    if (tile < 0 || tile >= t->n) {
        return;
    }
    int y = (tile / t->cols) * (ui_tiles_row_h() + GAP);
    if (y < t->top) {
        t->top = (int16_t)y;
    } else if (y + ui_tiles_row_h() > t->top + w->r.h) {
        t->top = (int16_t)(y + ui_tiles_row_h() - w->r.h);
    }
    t->top = (int16_t)clampi(t->top, 0, max_top(t, w));
}

/* ---- Drawing ---- */

static void draw_tile(const ui_tiles_t *t, int i, ui_rect_t r)
{
    const ui_tile_t *it = &t->tiles[i];
    bool on = it->flags & UI_TILE_ON, pressed = t->pressed && t->down == i;
    bool dark = on != pressed;
    ui_color_t bg = ui_role(dark ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(dark ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fill_round_rect(r, 4, bg);
    ui_draw_round_rect(r, 4, ui_role(UI_ROLE_FRAME));
    if (it->flags & UI_TILE_DIM) { /* can't be used: a dotted frame inside */
        ui_draw_dotted_hline(r.x + 3, r.y + 2, r.w - 6, fg);
        ui_draw_dotted_hline(r.x + 3, r.y + r.h - 3, r.w - 6, fg);
    }
    int tx = r.x + 4;
    if (it->icon >= 0) {
        ui_draw_sysicon(it->icon, r.x + 4, r.y + (r.h - 16) / 2, 1, fg);
        tx = r.x + 23;
    }
    int room = r.x + r.w - 3 - tx;
    if (room < 6) {
        return;
    }
    int y = r.y + 3;
    ui_text_draw_trunc(&ui_font_bold, tx, y, it->name, room, fg);
    ui_text_draw_trunc(&ui_font_small, tx, y + ui_font_bold.line_height + 1, it->state, room, fg);
}

static void draw(ui_widget_t *w)
{
    ui_tiles_t *t = (ui_tiles_t *)w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    t->top = (int16_t)clampi(t->top, 0, max_top(t, w));
    ui_rect_t clip_was = ui_fb_get_clip();
    ui_fb_set_clip(&w->r);
    for (int i = 0; i < t->n; i++) {
        ui_rect_t r = tile_rect(t, w, i);
        if (r.y + r.h > w->r.y && r.y < w->r.y + w->r.h) {
            draw_tile(t, i, r);
        }
    }
    int mt = max_top(t, w);
    if (mt > 0) { /* where the view is in all the rows */
        int total = rows(t) * (ui_tiles_row_h() + GAP);
        int bh = clampi(w->r.h * w->r.h / total, 8, w->r.h);
        int by = w->r.y + (w->r.h - bh) * t->top / mt;
        ui_fb_fill_rect(w->r.x + w->r.w - BAR_W, by, BAR_W, bh, ui_role(UI_ROLE_SCROLL_THUMB));
    }
    ui_fb_set_clip(&clip_was);
}

/* ---- The pen ---- */

static void post(ui_widget_t *w, int tile, bool held)
{
    evt_t e = {.type = EVT_CTL_SELECT};
    e.ctl.id = w->id;
    e.ctl.value = (int16_t)tile;
    e.ctl.col = held ? 1 : 0;
    evt_post(&e);
}

static bool handle(ui_widget_t *w, const evt_t *e)
{
    ui_tiles_t *t = (ui_tiles_t *)w->data;
    int x = e->pen.x, y = e->pen.y;
    if (e->type == EVT_PEN_DOWN) {
        t->down = (int16_t)tile_at(t, w, x, y);
        t->py = (int16_t)y;
        t->top0 = t->top;
        t->far = false;
        t->pressed = t->down >= 0 && !(t->tiles[t->down].flags & UI_TILE_DIM);
        t->down_at = hal_time_ms();
        draw(w);
        return true;
    }
    if (t->down < 0 && !t->pressed && e->type != EVT_PEN_MOVE && e->type != EVT_PEN_UP) {
        return false;
    }
    if (e->type == EVT_PEN_MOVE) {
        if (!t->far && (y - t->py > FAR_PX || t->py - y > FAR_PX)) {
            t->far = true;
            t->pressed = false;
        }
        if (t->far && max_top(t, w) > 0) {
            t->top = (int16_t)clampi(t->top0 - (y - t->py), 0, max_top(t, w));
        }
        draw(w);
        return true;
    }
    if (e->type != EVT_PEN_UP) {
        return false;
    }
    int i = t->down;
    bool tap = !t->far && i >= 0 && i == tile_at(t, w, x, y) && !(t->tiles[i].flags & UI_TILE_DIM);
    bool held = hal_time_ms() - t->down_at >= UI_TILES_HOLD_MS;
    t->down = -1;
    t->pressed = false;
    draw(w);
    if (tap || (held && !t->far && i >= 0)) {
        post(w, i, held);
    }
    return true;
}

/* ---- A phone's keys: each tile is a spot, OK taps it ---- */

static bool spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    ui_tiles_t *t = (ui_tiles_t *)w->data;
    if (i < 0 || i >= t->n) {
        return false;
    }
    ui_rect_t tr = tile_rect(t, w, i);
    if (tr.y < w->r.y || tr.y + tr.h > w->r.y + w->r.h) { /* out of sight: scroll it in */
        ui_tiles_reveal(t, w, i);
        tr = tile_rect(t, w, i);
    }
    *r = tr;
    return true;
}
