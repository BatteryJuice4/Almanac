/*
 * timeline.c — a day's timeline (timeline.h).
 */
#include "ui/timeline.h"

#include <stdio.h>
#include <string.h>

#include "os/dt.h"
#include "os/evt.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

enum { PEN_NONE, PEN_EMPTY, PEN_ITEM, PEN_END };

#define FAR_PX 4  /* the pen moved this far: a drag, not a tap */
#define END_PX 5  /* the bottom of a block where dragging moves its end */
#define BAR_W 3   /* the scroll mark at the right */

static void draw(ui_widget_t *w);
static bool handle(ui_widget_t *w, const evt_t *e);
static bool spot(ui_widget_t *w, int i, ui_rect_t *r);
static bool key(ui_widget_t *w, int k);

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

int ui_timeline_hour_h(void)
{
    return ui_font_std.line_height + 10; /* two lines of small text in half an hour */
}

void ui_timeline_init(ui_timeline_t *t, ui_tl_item_t *items, int first_hour, int last_hour,
                      int step, int flags)
{
    *t = (ui_timeline_t){.gadget = {.draw = draw, .handle = handle, .spot = spot, .key = key},
                         .items = items,
                         .first_hour = (int8_t)first_hour,
                         .last_hour = (int8_t)last_hour,
                         .step = (int16_t)step,
                         .flags = (uint8_t)flags,
                         .now_min = -1,
                         .chosen = -1,
                         .item = -1,
                         .k_item = -1,
                         .k_min = -1};
}

/* ---- Geometry ---- */

static int content_h(const ui_timeline_t *t)
{
    return (t->last_hour - t->first_hour) * ui_timeline_hour_h();
}

static int max_top(const ui_timeline_t *t, const ui_widget_t *w)
{
    int m = content_h(t) - w->r.h;
    return m > 0 ? m : 0;
}

static int y_of(const ui_timeline_t *t, const ui_widget_t *w, int minute)
{
    return w->r.y - t->top + (minute - t->first_hour * 60) * ui_timeline_hour_h() / 60;
}

static int minute_at(const ui_timeline_t *t, const ui_widget_t *w, int y)
{
    int py = y - w->r.y + t->top;
    int m = t->first_hour * 60 + (py * 60 + (py < 0 ? -ui_timeline_hour_h() + 1 : 0)) /
                                     ui_timeline_hour_h();
    return clampi(m, t->first_hour * 60, t->last_hour * 60);
}

static int snap_down(const ui_timeline_t *t, int m)
{
    return m - m % t->step;
}

static int snap(const ui_timeline_t *t, int delta)
{
    int s = t->step;
    return delta >= 0 ? (delta + s / 2) / s * s : -((-delta + s / 2) / s * s);
}

static int label_w(const ui_timeline_t *t)
{
    int wmax = 0;
    for (int h = t->first_hour; h < t->last_hour; h++) {
        char s[16];
        dt_format_hour(h, s, sizeof(s));
        int tw = ui_text_width(&ui_font_small, s);
        wmax = tw > wmax ? tw : wmax;
    }
    return wmax + 9; /* room for the "now" arrow */
}

void ui_timeline_scroll_to(ui_timeline_t *t, const ui_widget_t *w, int minute)
{
    int py = (minute - t->first_hour * 60) * ui_timeline_hour_h() / 60;
    t->top = (int16_t)clampi(py, 0, max_top(t, w));
}

/* An item's times while the pen drags it. */
static void times_of(const ui_timeline_t *t, int i, int *start, int *end)
{
    if (i == t->item && t->far && (t->mode == PEN_ITEM || t->mode == PEN_END) &&
        (t->flags & UI_TL_MOVE) && !(t->items[i].flags & UI_TL_FIXED)) {
        *start = t->d_start;
        *end = t->d_end;
    } else {
        *start = t->items[i].start;
        *end = t->items[i].end;
    }
}

/* Columns for overlapping items: col[i] of cols[i]. Items in a run of overlaps share the run's
 * number of columns; each takes the first column free at its start. */
static void layout(const ui_timeline_t *t, int8_t *col, int8_t *cols)
{
    int n = t->n;
    int8_t order[UI_TL_MAX];
    int s[UI_TL_MAX], e[UI_TL_MAX];
    int min_px = ui_font_std.line_height + 2; /* the least a block is drawn */
    for (int i = 0; i < n; i++) {
        times_of(t, i, &s[i], &e[i]);
        int px = (e[i] - s[i]) * ui_timeline_hour_h() / 60;
        if (px < min_px) { /* drawn taller than it is: it overlaps as drawn */
            e[i] = s[i] + (min_px * 60 + ui_timeline_hour_h() - 1) / ui_timeline_hour_h();
        }
        order[i] = (int8_t)i;
    }
    for (int i = 1; i < n; i++) { /* by start, then longer first; stable */
        int8_t k = order[i];
        int j = i - 1;
        while (j >= 0 && (s[order[j]] > s[k] || (s[order[j]] == s[k] && e[order[j]] < e[k]))) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = k;
    }
    int run = 0, run_end = -1;
    int col_end[UI_TL_MAX];
    int used = 0;
    for (int k = 0; k <= n; k++) {
        int i = k < n ? order[k] : -1;
        if (k == n || s[i] >= run_end) { /* the run ends: its items share its columns */
            for (int j = run; j < k; j++) {
                cols[order[j]] = (int8_t)used;
            }
            if (k == n) {
                break;
            }
            run = k;
            used = 0;
            run_end = -1;
        }
        int c = 0;
        while (c < used && col_end[c] > s[i]) {
            c++;
        }
        if (c == used) {
            used++;
        }
        col_end[c] = e[i];
        col[i] = (int8_t)c;
        run_end = e[i] > run_end ? e[i] : run_end;
    }
}

static ui_rect_t block_rect(const ui_timeline_t *t, const ui_widget_t *w, int i, int col,
                            int cols)
{
    int start, end;
    times_of(t, i, &start, &end);
    int x0 = w->r.x + label_w(t) + 1, bw = w->r.w - label_w(t) - 2 - BAR_W;
    int cw = bw / (cols > 0 ? cols : 1);
    int y0 = y_of(t, w, start), y1 = y_of(t, w, end);
    int min_px = ui_font_std.line_height + 2;
    if (y1 - y0 < min_px) {
        y1 = y0 + min_px;
    }
    return (ui_rect_t){(int16_t)(x0 + col * cw), (int16_t)(y0 + 1), (int16_t)(cw - 1),
                       (int16_t)(y1 - y0 - 1)};
}

static int item_at(const ui_timeline_t *t, const ui_widget_t *w, int x, int y)
{
    int8_t col[UI_TL_MAX], cols[UI_TL_MAX];
    layout(t, col, cols);
    for (int i = t->n - 1; i >= 0; i--) {
        ui_rect_t r = block_rect(t, w, i, col[i], cols[i]);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            return i;
        }
    }
    return -1;
}

void ui_timeline_reveal(ui_timeline_t *t, const ui_widget_t *w, int item)
{
    if (item < 0 || item >= t->n) {
        return;
    }
    int y0 = y_of(t, w, t->items[item].start) - w->r.y, y1 = y_of(t, w, t->items[item].end) - w->r.y;
    if (y1 > w->r.h) {
        t->top = (int16_t)(t->top + y1 - w->r.h);
        y0 -= y1 - w->r.h;
    }
    if (y0 < 0) {
        t->top = (int16_t)(t->top + y0);
    }
    t->top = (int16_t)clampi(t->top, 0, max_top(t, w));
}

/* ---- Drawing ---- */

static void draw_block(const ui_timeline_t *t, int i, ui_rect_t r)
{
    const ui_tl_item_t *it = &t->items[i];
    bool sel = i == t->chosen;
    ui_color_t bg = ui_role(sel ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    ui_fb_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FRAME));
    int tx = r.x + 3;
    if (it->flags & UI_TL_MARK) {
        ui_fb_fill_rect(r.x + 1, r.y + 1, 3, r.h - 2, ui_role(sel ? UI_ROLE_SELECT_TEXT
                                                                 : UI_ROLE_ACCENT));
        tx = r.x + 6;
    }
    int room = r.x + r.w - 2 - tx;
    if (room < 4) {
        return;
    }
    const ui_font_t *fn = &ui_font_std;
    ui_text_draw_trunc(fn, tx, r.y + 1, it->title, room, fg);
    if (r.h >= fn->line_height + ui_font_small.line_height + 2) {
        int start, end;
        times_of(t, i, &start, &end);
        char a[16], b[16], s[40];
        dt_format_time_tight(start / 60, start % 60, a, sizeof(a));
        dt_format_time_tight(end / 60 % 24, end % 60, b, sizeof(b));
        snprintf(s, sizeof(s), "%s-%s", a, b);
        ui_text_draw_trunc(&ui_font_small, tx, r.y + 1 + fn->line_height, s, room, fg);
    }
}

static void draw(ui_widget_t *w)
{
    ui_timeline_t *t = (ui_timeline_t *)w->data;
    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t clip = ui_rect_intersect(old, w->r);
    if (clip.w <= 0 || clip.h <= 0) {
        return;
    }
    ui_fb_set_clip(&clip);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_color_t text = ui_role(UI_ROLE_TEXT), line = ui_role(UI_ROLE_FRAME);
    int lw = label_w(t), right = w->r.w - lw - BAR_W;
    for (int h = t->first_hour; h <= t->last_hour; h++) {
        int y = y_of(t, w, h * 60);
        if (y > w->r.y + w->r.h) {
            break;
        }
        if (h > t->first_hour && h < t->last_hour) {
            ui_fb_hline(w->r.x + lw - 2, y, right + 2, line);
        }
        if (h < t->last_hour) {
            char s[16];
            dt_format_hour(h, s, sizeof(s));
            ui_text_draw(&ui_font_small, w->r.x + lw - 7 - ui_text_width(&ui_font_small, s),
                         y + 2, s, text);
            ui_draw_dotted_hline(w->r.x + lw, y + ui_timeline_hour_h() / 2, right, line);
        }
    }
    ui_fb_vline(w->r.x + lw - 1, w->r.y, w->r.h, line);
    /* the time now, under the blocks so that their titles stay readable */
    if ((t->flags & UI_TL_NOW) && t->now_min >= t->first_hour * 60 &&
        t->now_min <= t->last_hour * 60) {
        int y = y_of(t, w, t->now_min);
        ui_color_t acc = ui_role(UI_ROLE_ACCENT);
        ui_fb_fill_rect(w->r.x + lw - 1, y, right + 1, 2, acc);
        for (int k = 0; k < 4; k++) { /* a small arrow at the hours' edge */
            ui_fb_vline(w->r.x + lw - 5 + k, y - (3 - k), 2 + 2 * (3 - k), acc);
        }
    }
    int8_t col[UI_TL_MAX], cols[UI_TL_MAX];
    layout(t, col, cols);
    for (int i = 0; i < t->n; i++) {
        if (i != t->item || t->mode == PEN_NONE) {
            draw_block(t, i, block_rect(t, w, i, col[i], cols[i]));
        }
    }
    if (t->item >= 0 && t->item < t->n && t->mode != PEN_NONE) { /* the one in the pen, on top */
        draw_block(t, t->item, block_rect(t, w, t->item, col[t->item], cols[t->item]));
    }
    int mt = max_top(t, w);
    if (mt > 0) { /* where the view is in the day */
        int ch = content_h(t);
        int th = w->r.h * w->r.h / ch, ty = (w->r.h - th) * t->top / mt;
        th = th < 8 ? 8 : th;
        ty = clampi(ty, 0, w->r.h - th);
        ui_fb_fill_dither(w->r.x + w->r.w - BAR_W + 1, w->r.y, BAR_W - 1, w->r.h, line);
        ui_fb_fill_rect(w->r.x + w->r.w - BAR_W + 1, w->r.y + ty, BAR_W - 1, th, text);
    }
    ui_fb_set_clip(&old);
}

/* ---- The pen ---- */

static void post(ui_widget_t *w, ui_timeline_t *t, int what, int item, int minute)
{
    t->what = (uint8_t)what;
    t->news_item = (int16_t)item;
    t->news_min = (int16_t)minute;
    evt_t e = {.type = EVT_CTL_SELECT};
    e.ctl.id = w->id;
    e.ctl.value = (int16_t)((item + 1) | (what << 8)); /* both, so news never mix */
    e.ctl.col = (int16_t)minute;
    evt_post(&e);
}

static bool movable(const ui_timeline_t *t, int i)
{
    return (t->flags & UI_TL_MOVE) && i >= 0 && !(t->items[i].flags & UI_TL_FIXED);
}

static bool handle(ui_widget_t *w, const evt_t *e)
{
    ui_timeline_t *t = (ui_timeline_t *)w->data;
    int x = e->pen.x, y = e->pen.y;
    if (e->type == EVT_PEN_DOWN) {
        int i = item_at(t, w, x, y);
        t->item = (int16_t)i;
        t->py = (int16_t)y;
        t->top0 = t->top;
        t->far = false;
        t->m0 = (int16_t)minute_at(t, w, y);
        if (i < 0) {
            t->mode = PEN_EMPTY;
            return true;
        }
        t->d_start = t->items[i].start;
        t->d_end = t->items[i].end;
        int8_t col[UI_TL_MAX], cols[UI_TL_MAX];
        layout(t, col, cols);
        ui_rect_t r = block_rect(t, w, i, col[i], cols[i]);
        t->mode = movable(t, i) && y >= r.y + r.h - END_PX ? PEN_END : PEN_ITEM;
        return true;
    }
    if (t->mode == PEN_NONE) {
        return false;
    }
    if (e->type == EVT_PEN_MOVE) {
        if (!t->far && (y - t->py > FAR_PX || t->py - y > FAR_PX)) {
            t->far = true;
        }
        if (!t->far) {
            return true;
        }
        if (t->mode == PEN_EMPTY) {
            t->top = (int16_t)clampi(t->top0 - (y - t->py), 0, max_top(t, w));
            draw(w);
            return true;
        }
        if (!movable(t, t->item)) {
            return true;
        }
        int step = ui_timeline_hour_h() / 4 > 0 ? ui_timeline_hour_h() / 4 : 1;
        if (y < w->r.y + 6 && t->top > 0) { /* at an edge: the day scrolls under it */
            t->top = (int16_t)clampi(t->top - step, 0, max_top(t, w));
        } else if (y > w->r.y + w->r.h - 6 && t->top < max_top(t, w)) {
            t->top = (int16_t)clampi(t->top + step, 0, max_top(t, w));
        }
        int delta = snap(t, minute_at(t, w, y) - t->m0);
        const ui_tl_item_t *it = &t->items[t->item];
        int lo = t->first_hour * 60, hi = t->last_hour * 60;
        if (t->mode == PEN_ITEM) {
            int dur = it->end - it->start;
            int s = clampi(it->start + delta, lo, hi - dur > lo ? hi - dur : lo);
            t->d_start = (int16_t)s;
            t->d_end = (int16_t)(s + dur);
        } else {
            int end = clampi(it->end + delta, it->start + t->step, 1440);
            t->d_end = (int16_t)(end > hi && it->end <= hi ? hi : end);
        }
        draw(w);
        return true;
    }
    /* EVT_PEN_UP */
    int mode = t->mode, i = t->item;
    t->mode = PEN_NONE;
    t->item = -1;
    if (mode == PEN_EMPTY) {
        if (!t->far) {
            int had = t->chosen;
            t->chosen = -1;
            if (had >= 0) {
                draw(w);
            }
            post(w, t, UI_TL_TAPPED, -1, snap_down(t, minute_at(t, w, y)));
        }
        return true;
    }
    if (i < 0 || i >= t->n) {
        return true;
    }
    ui_tl_item_t *it = &t->items[i];
    t->chosen = (int16_t)i;
    if (t->far && movable(t, i) && (t->d_start != it->start || t->d_end != it->end)) {
        bool moved = mode == PEN_ITEM;
        it->start = t->d_start;
        it->end = t->d_end;
        draw(w);
        post(w, t, moved ? UI_TL_MOVED : UI_TL_RESIZED, i, moved ? it->start : it->end);
        return true;
    }
    draw(w);
    post(w, t, UI_TL_CHOSEN, i, it->start);
    return true;
}

/* ---- A phone's keys ---- */

/* The empty times they stop at: every half hour, or every step when that is longer. */
static int slot_min(const ui_timeline_t *t)
{
    return t->step > 30 ? t->step : 30;
}

static bool taken(const ui_timeline_t *t, int minute)
{
    for (int i = 0; i < t->n; i++) {
        if (t->items[i].start < minute + slot_min(t) && t->items[i].end > minute) {
            return true;
        }
    }
    return false;
}

/* Puts the keys on what begins at `minute`: its first item, or the empty time. */
static void keys_to(ui_timeline_t *t, int minute)
{
    int8_t col[UI_TL_MAX], cols[UI_TL_MAX];
    layout(t, col, cols);
    t->k_min = (int16_t)minute;
    t->k_item = -1;
    for (int i = 0; i < t->n; i++) {
        if (t->items[i].start == minute && (t->k_item < 0 || col[i] < col[t->k_item])) {
            t->k_item = (int16_t)i;
        }
    }
}

/* Still right after the app changed the items? Else on the first thing in sight. */
static void keys_check(ui_timeline_t *t, const ui_widget_t *w)
{
    if (t->k_item >= t->n || (t->k_item >= 0 && t->items[t->k_item].start != t->k_min) ||
        (t->k_item < 0 && t->k_min >= 0 && taken(t, t->k_min))) {
        t->k_item = -1;
        for (int i = 0; i < t->n; i++) {
            if (t->k_min >= 0 && t->items[i].start <= t->k_min + slot_min(t) - 1 &&
                t->items[i].end > t->k_min) {
                t->k_item = (int16_t)i; /* one just added at the empty time */
                t->k_min = t->items[i].start;
                return;
            }
        }
        if (t->k_min >= 0 && !taken(t, t->k_min)) {
            return;
        }
        t->k_min = -1;
    }
    if (t->k_min < 0) {
        int first = minute_at(t, w, w->r.y), best = -1;
        for (int i = 0; i < t->n; i++) {
            int s = t->items[i].start;
            if (s >= first && s < minute_at(t, w, w->r.y + w->r.h - 8) &&
                (best < 0 || s < t->items[best].start)) {
                best = i;
            }
        }
        int slot = slot_min(t);
        keys_to(t, best >= 0 ? t->items[best].start : (first + slot - 1) / slot * slot);
    }
}

static bool spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    ui_timeline_t *t = (ui_timeline_t *)w->data;
    if (i != 0) {
        return false;
    }
    keys_check(t, w);
    if (t->k_item >= 0) {
        int8_t col[UI_TL_MAX], cols[UI_TL_MAX];
        layout(t, col, cols);
        *r = block_rect(t, w, t->k_item, col[t->k_item], cols[t->k_item]);
    } else {
        int y = y_of(t, w, t->k_min), x = w->r.x + label_w(t);
        *r = ui_rect(x, y, w->r.w - label_w(t) - BAR_W, y_of(t, w, t->k_min + 30) - y + 1);
    }
    ui_rect_t in = ui_rect_intersect(*r, w->r);
    *r = in.w > 4 && in.h > 4 ? in : ui_rect(w->r.x, w->r.y, w->r.w, 5); /* scrolled away */
    return true;
}

/* Scrolls so that the place the keys are on shows. */
static void keys_show(ui_timeline_t *t, const ui_widget_t *w)
{
    if (t->k_item >= 0) {
        ui_timeline_reveal(t, w, t->k_item);
        return;
    }
    int y0 = y_of(t, w, t->k_min) - w->r.y, y1 = y_of(t, w, t->k_min + 30) + 1 - w->r.y;
    int by = y0 < 0 ? y0 : y1 > w->r.h ? y1 - w->r.h : 0;
    t->top = (int16_t)clampi(t->top + by, 0, max_top(t, w));
}

static bool key(ui_widget_t *w, int k)
{
    ui_timeline_t *t = (ui_timeline_t *)w->data;
    keys_check(t, w);
    if (k == KEY_OK) {
        t->chosen = t->k_item;
        post(w, t, t->k_item >= 0 ? UI_TL_CHOSEN : UI_TL_TAPPED, t->k_item, t->k_min);
        return true;
    }
    if (k == KEY_UP || k == KEY_DOWN) { /* the next thing that begins, an item or an empty time */
        int dir = k == KEY_DOWN ? 1 : -1, best = -1, slot = slot_min(t);
        for (int i = 0; i < t->n; i++) {
            int s = t->items[i].start;
            if ((s - t->k_min) * dir > 0 && (best < 0 || (best - s) * dir > 0)) {
                best = s;
            }
        }
        for (int m = t->first_hour * 60; m < t->last_hour * 60; m += slot) {
            if ((m - t->k_min) * dir > 0 && (best < 0 || (best - m) * dir > 0) && !taken(t, m)) {
                best = m;
            }
        }
        if (best < t->first_hour * 60 || best >= t->last_hour * 60) {
            return false;
        }
        keys_to(t, best);
        keys_show(t, w);
        return true;
    }
    if (t->k_item < 0) {
        return false;
    }
    int8_t col[UI_TL_MAX], cols[UI_TL_MAX]; /* Left and Right: the ones beside it */
    layout(t, col, cols);
    const ui_tl_item_t *at = &t->items[t->k_item];
    int dir = k == KEY_RIGHT ? 1 : -1, best = -1;
    for (int i = 0; i < t->n; i++) {
        int d = (col[i] - col[t->k_item]) * dir;
        if (d > 0 && t->items[i].start < at->end && t->items[i].end > at->start &&
            (best < 0 || d < (col[best] - col[t->k_item]) * dir)) {
            best = i;
        }
    }
    if (best < 0) {
        return false;
    }
    t->k_item = (int16_t)best;
    t->k_min = t->items[best].start;
    keys_show(t, w);
    return true;
}
