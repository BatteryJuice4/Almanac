/*
 * form.c — widget drawing and pen tracking. Modal UI (popup lists, menus, alerts) lives
 * in modal.c.
 */
#include "ui/form.h"

#include <string.h>

#include "os/os.h"

#define BUTTON_RADIUS   3
#define CHECK_BOX       12
#define CHECK_GAP       5
#define POPUP_ARROW_W   7
#define SCROLL_ARROW_H  9
#define REPEAT_FIRST    400 /* ms before a held control starts repeating */
#define REPEAT_NEXT     100
#define SLIDER_THUMB_W  9
#define STEPPER_ARROW_W 11
#define TAB_PAD         12

/* Scroll bar parts (track_part). */
enum { PART_NONE, PART_UP, PART_DOWN, PART_PAGE_UP, PART_PAGE_DOWN, PART_THUMB };
/* List arrow parts. */
#define LIST_ARROW_UP   UI_LIST_ARROW_UP
#define LIST_ARROW_DOWN UI_LIST_ARROW_DOWN

static const ui_font_t *wfont(const ui_widget_t *w)
{
    return w->font ? w->font : &ui_font_std;
}

static inline bool visible(const ui_widget_t *w)
{
    return !(w->flags & UI_F_HIDDEN);
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* ---- Field layout ---------------------------------------------------------------------- */

#define FIELD_MAX_LINES 512

static uint16_t s_ls[FIELD_MAX_LINES + 1]; /* line start offsets, then len */
static int s_nls;
static const char *s_lbase;

static void layout_line(void *ctx, const char *start, int len)
{
    (void)ctx;
    (void)len;
    if (s_nls < FIELD_MAX_LINES) {
        s_ls[s_nls++] = (uint16_t)(start - s_lbase);
    }
}

/* Breaks the field into lines (into s_ls). Returns the line count (>= 1). */
static int field_layout(const ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    fd->len = (uint16_t)strlen(fd->buf);
    s_nls = 0;
    s_lbase = fd->buf;
    if (fd->multiline) {
        ui_text_wrap(wfont(w), fd->buf, w->r.w - 2, layout_line, NULL);
        if (fd->len > 0 && fd->buf[fd->len - 1] == '\n' && s_nls < FIELD_MAX_LINES) {
            s_ls[s_nls++] = fd->len;
        }
    }
    if (s_nls == 0) {
        s_ls[s_nls++] = 0;
    }
    s_ls[s_nls] = fd->len;
    return s_nls;
}

int ui_field_line_count(const ui_widget_t *w)
{
    return field_layout(w);
}

static int field_visible_lines(const ui_widget_t *w)
{
    const ui_field_t *fd = w->data;
    int n = fd->multiline ? w->r.h / wfont(w)->line_height : 1;
    return n > 0 ? n : 1;
}

/* Bytes of line i that are drawn (excludes the line break). Layout must be current. */
static int line_len(const ui_field_t *fd, int i)
{
    int start = s_ls[i], end = s_ls[i + 1];
    while (end > start && (fd->buf[end - 1] == '\n')) {
        end--;
    }
    return end - start;
}

static int cursor_line(const ui_field_t *fd, int n)
{
    int line = 0;
    for (int i = 0; i < n; i++) {
        if (s_ls[i] <= fd->cursor) {
            line = i;
        }
    }
    return line;
}

/* Keeps the cursor on screen and `top` in range. Layout must be current. */
static void field_scroll_to_cursor(ui_widget_t *w, int n)
{
    ui_field_t *fd = w->data;
    int vis = field_visible_lines(w);
    int cl = cursor_line(fd, n);
    if (cl < fd->top) {
        fd->top = (uint16_t)cl;
    } else if (cl >= fd->top + vis) {
        fd->top = (uint16_t)(cl - vis + 1);
    }
    int max_top = n > vis ? n - vis : 0;
    if (fd->top > max_top) {
        fd->top = (uint16_t)max_top;
    }
}

/* ---- Drawing --------------------------------------------------------------------------- */

static void draw_widget(ui_form_t *f, ui_widget_t *w, bool pressed);

void ui_widget_draw(ui_form_t *f, ui_widget_t *w, bool pressed)
{
    draw_widget(f, w, pressed);
}

static void gray_out(ui_rect_t r)
{
    ui_fb_fill_dither(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
}

static void draw_label(ui_widget_t *w)
{
    const ui_font_t *fn = wfont(w);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    const char *t = w->text ? w->text : "";
    int tw = ui_text_width(fn, t);
    int x = w->r.x;
    if (w->flags & UI_F_RIGHT) {
        x = w->r.x + w->r.w - tw;
    } else if (w->flags & UI_F_CENTER) {
        x = w->r.x + (w->r.w - tw) / 2;
    }
    ui_text_draw_trunc(fn, x, ui_text_center_y(fn, w->r.y, w->r.h), t, w->r.w,
                       ui_role(UI_ROLE_TEXT));
}

static void draw_button(ui_widget_t *w, bool pressed)
{
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fill_round_rect(w->r, BUTTON_RADIUS, bg);
    if (!(w->flags & UI_F_NOFRAME)) {
        ui_draw_round_rect(w->r, BUTTON_RADIUS, ui_role(UI_ROLE_FRAME));
    }
    ui_rect_t in = {w->r.x + 2, w->r.y, w->r.w - 4, w->r.h};
    ui_draw_text_centered(wfont(w), in, w->text ? w->text : "", fg);
    if (w->flags & UI_F_DISABLED) {
        gray_out(in);
    }
}

static void draw_push(ui_widget_t *w, bool pressed)
{
    bool lit = (w->flags & UI_F_ON) || pressed;
    ui_color_t bg = ui_role(lit ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    ui_rect_t in = {w->r.x + 1, w->r.y, w->r.w - 2, w->r.h};
    ui_draw_text_centered(wfont(w), in, w->text ? w->text : "", fg);
    if (w->flags & UI_F_DISABLED) {
        gray_out(in);
    }
}

static void draw_check(ui_widget_t *w, bool pressed)
{
    const ui_font_t *fn = wfont(w);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int bx = w->r.x, by = w->r.y + (w->r.h - CHECK_BOX) / 2;
    if (pressed) {
        ui_fb_fill_rect(bx, by, CHECK_BOX, CHECK_BOX, ui_role(UI_ROLE_SELECT_BG));
    }
    ui_draw_round_rect(ui_rect(bx, by, CHECK_BOX, CHECK_BOX), 1, ui_role(UI_ROLE_FRAME));
    if (w->flags & UI_F_ON) {
        ui_draw_check(bx + 2, by + 2, ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
    }
    if (w->text) {
        int tx = bx + CHECK_BOX + CHECK_GAP;
        ui_text_draw_trunc(fn, tx, ui_text_center_y(fn, w->r.y, w->r.h), w->text,
                           w->r.x + w->r.w - tx, ui_role(UI_ROLE_TEXT));
    }
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

static void draw_popup(ui_widget_t *w, bool pressed)
{
    const ui_font_t *fn = wfont(w);
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    int ay = w->r.y + (w->r.h - (POPUP_ARROW_W + 1) / 2) / 2;
    ui_draw_arrow_down(w->r.x + 1, ay, POPUP_ARROW_W, pressed ? fg : ui_role(UI_ROLE_FRAME));
    int tx = w->r.x + POPUP_ARROW_W + 5;
    ui_text_draw_trunc(fn, tx, ui_text_center_y(fn, w->r.y, w->r.h), w->text ? w->text : "",
                       w->r.x + w->r.w - tx, fg);
}

static void draw_field(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    int lh = fn->line_height;
    int n = field_layout(w);
    if (fd->cursor > fd->len) {
        fd->cursor = fd->len;
    }
    field_scroll_to_cursor(w, n);

    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t clip = ui_rect_intersect(old, w->r);
    ui_fb_set_clip(&clip);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));

    int vis = field_visible_lines(w);
    int cl = cursor_line(fd, n);
    bool focused = f && f->focus == w->id && fd->editable;
    for (int i = 0; i < vis; i++) {
        int line = fd->top + i;
        int y = w->r.y + i * lh;
        if (fd->editable || fd->multiline) {
            ui_draw_dotted_hline(w->r.x, y + lh - 1, w->r.w, ui_role(UI_ROLE_FIELD_LINE));
        }
        if (line >= n) {
            continue;
        }
        ui_text_draw_n(fn, w->r.x + 1, y + 1, fd->buf + s_ls[line], line_len(fd, line),
                       ui_role(UI_ROLE_FIELD_TEXT));
        if (focused && line == cl) {
            /* In the spacing column after the previous glyph. */
            int k = fd->cursor - s_ls[line];
            int cx = w->r.x + (k > 0 ? 1 + ui_text_width_n(fn, fd->buf + s_ls[line], k) : 0);
            ui_fb_vline(cx, y + 1, fn->height - 1, ui_role(UI_ROLE_CURSOR));
        }
    }
    ui_fb_set_clip(&old);
}

static void scroll_geometry(const ui_widget_t *w, int *ty, int *th, int *thumb_y, int *thumb_h)
{
    const ui_scroll_t *s = w->data;
    *ty = w->r.y + SCROLL_ARROW_H;
    *th = w->r.h - 2 * SCROLL_ARROW_H;
    int range = s->max - s->min;
    if (range <= 0 || *th <= 0) {
        *thumb_y = *ty;
        *thumb_h = 0;
        return;
    }
    int page = s->page > 0 ? s->page : 1;
    int h = *th * page / (range + page);
    if (h < 6) {
        h = 6;
    }
    if (h > *th) {
        h = *th;
    }
    *thumb_h = h;
    *thumb_y = *ty + (*th - h) * (s->value - s->min) / range;
}

static void draw_scroll(ui_widget_t *w)
{
    const ui_scroll_t *s = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (s->max <= s->min) {
        return; /* nothing to scroll: hidden, like the classic devices */
    }
    int ax = w->r.x + (w->r.w - 7) / 2;
    ui_color_t up = ui_role(s->value > s->min ? UI_ROLE_FRAME : UI_ROLE_SCROLL_TRACK);
    ui_color_t dn = ui_role(s->value < s->max ? UI_ROLE_FRAME : UI_ROLE_SCROLL_TRACK);
    ui_draw_arrow_up(ax, w->r.y + 2, 7, up);
    ui_draw_arrow_down(ax, w->r.y + w->r.h - SCROLL_ARROW_H + 3, 7, dn);
    if (s->value <= s->min) {
        ui_fb_fill_dither(ax, w->r.y + 2, 7, 4, ui_role(UI_ROLE_FORM_BG));
    }
    if (s->value >= s->max) {
        ui_fb_fill_dither(ax, w->r.y + w->r.h - SCROLL_ARROW_H + 3, 7, 4, ui_role(UI_ROLE_FORM_BG));
    }
    int ty, th, tby, tbh;
    scroll_geometry(w, &ty, &th, &tby, &tbh);
    int cx = w->r.x + (w->r.w - 4) / 2;
    ui_fb_fill_dither(cx, ty, 4, th, ui_role(UI_ROLE_SCROLL_TRACK));
    ui_fb_fill_rect(cx - 1, tby, 6, tbh, ui_role(UI_ROLE_SCROLL_THUMB));
}

int ui_list_visible_rows(const ui_widget_t *w)
{
    int n = (w->r.h - 2) / wfont(w)->line_height;
    return n > 0 ? n : 1;
}

void ui_list_draw_rows(ui_widget_t *w, int hilite)
{
    ui_list_t *l = w->data;
    const ui_font_t *fn = wfont(w);
    int lh = fn->line_height;
    int vis = ui_list_visible_rows(w);
    bool more_up = l->top > 0, more_down = l->top + vis < l->count;
    ui_fb_fill_rect(w->r.x + 1, w->r.y + 1, w->r.w - 2, w->r.h - 2, ui_role(UI_ROLE_MENU_BG));
    for (int i = 0; i < vis; i++) {
        int idx = l->top + i;
        if (idx >= l->count) {
            break;
        }
        ui_rect_t row = {w->r.x + 1, w->r.y + 1 + i * lh, w->r.w - 2, lh};
        bool sel = idx == hilite;
        if (sel) {
            ui_fb_fill_rect(row.x, row.y, row.w, row.h, ui_role(UI_ROLE_SELECT_BG));
        }
        int text_w = row.w - 6 - ((more_up || more_down) ? 10 : 0);
        if (l->draw_item) {
            l->draw_item(idx, row, sel);
        } else {
            ui_text_draw_trunc(fn, row.x + 3, ui_text_center_y(fn, row.y, row.h), l->items[idx],
                               text_w, ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_MENU_TEXT));
        }
    }
    int ax = w->r.x + w->r.w - 10;
    if (more_up) {
        ui_draw_arrow_up(ax, w->r.y + 4, 7, ui_role(UI_ROLE_FRAME));
    }
    if (more_down) {
        ui_draw_arrow_down(ax, w->r.y + 1 + vis * lh - 7, 7, ui_role(UI_ROLE_FRAME));
    }
}

static void draw_list(ui_widget_t *w)
{
    ui_list_t *l = w->data;
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    ui_list_draw_rows(w, l->sel);
}

int ui_table_visible_rows(const ui_widget_t *w)
{
    const ui_table_t *t = w->data;
    int n = t->row_h ? w->r.h / t->row_h : 0;
    return n > 0 ? n : 1;
}

/* A column whose width is 0 takes what the others leave (so a wider table widens it);
 * without one, the last column does. No widths at all (NULL): equal columns, the last
 * taking the odd pixels. */
static int table_col_w(const ui_table_t *t, int col, int total)
{
    if (!t->col_w) {
        int each = total / t->cols;
        return col < t->cols - 1 ? each : total - each * (t->cols - 1);
    }
    int flex = t->cols - 1, fixed = 0;
    for (int c = 0; c < t->cols; c++) {
        if (t->col_w[c] == 0 && flex == t->cols - 1 && c < t->cols - 1) {
            flex = c;
        }
    }
    if (col != flex) {
        return t->col_w[col];
    }
    for (int c = 0; c < t->cols; c++) {
        fixed += c == flex ? 0 : t->col_w[c];
    }
    return total - fixed;
}

static int table_col_x(const ui_widget_t *w, int col, int *width)
{
    const ui_table_t *t = w->data;
    int x = w->r.x;
    for (int c = 0; c < col; c++) {
        x += table_col_w(t, c, w->r.w);
    }
    *width = table_col_w(t, col, w->r.w);
    return x;
}

static void draw_table(ui_widget_t *w)
{
    ui_table_t *t = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int vis = ui_table_visible_rows(w);
    ui_rect_t old = ui_fb_get_clip();
    for (int i = 0; i < vis; i++) {
        int row = t->top + i;
        if (row >= t->rows) {
            break;
        }
        int y = w->r.y + i * t->row_h;
        bool sel = row == t->sel;
        ui_fb_set_clip(&old); /* the previous row left a cell's clip */
        if (sel) {
            ui_fb_fill_rect(w->r.x, y, w->r.w, t->row_h, ui_role(UI_ROLE_SELECT_BG));
        }
        for (int c = 0; c < t->cols; c++) {
            int cw;
            int x = table_col_x(w, c, &cw);
            ui_rect_t cell = {x, y, cw, t->row_h};
            ui_rect_t clip = ui_rect_intersect(old, cell);
            ui_fb_set_clip(&clip);
            if (t->draw_cell) {
                t->draw_cell(t->ctx, row, c, cell, sel);
            }
        }
    }
    ui_fb_set_clip(&old);
}

/* ---- Selector, slider, progress bar, stepper, tabs, bitmap (2026-11-26) ---------------- */

static int range_clamp(const ui_range_t *g, int v)
{
    int step = g->step > 0 ? g->step : 1;
    v = clampi(v, g->min, g->max);
    int snapped = g->min + (v - g->min + step / 2) / step * step;
    return snapped > g->max ? g->max : snapped;
}

static void draw_selector(ui_widget_t *w, bool pressed)
{
    const ui_font_t *fn = wfont(w);
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    ui_draw_dotted_hline(w->r.x, w->r.y, w->r.w, fr);
    ui_draw_dotted_hline(w->r.x, w->r.y + w->r.h - 1, w->r.w, fr);
    ui_draw_dotted_vline(w->r.x, w->r.y, w->r.h, fr);
    ui_draw_dotted_vline(w->r.x + w->r.w - 1, w->r.y, w->r.h, fr);
    ui_rect_t in = {(int16_t)(w->r.x + 3), w->r.y, (int16_t)(w->r.w - 6), w->r.h};
    ui_draw_text_centered(fn, in, w->text ? w->text : "", fg);
    if (w->flags & UI_F_DISABLED) {
        gray_out(in);
    }
}

/* Slider track: x0 and its length, in which the thumb's left edge moves. */
static void slider_span(const ui_widget_t *w, int *x0, int *span)
{
    *x0 = w->r.x;
    *span = w->r.w - SLIDER_THUMB_W;
    if (*span < 1) {
        *span = 1;
    }
}

static void draw_slider(ui_widget_t *w, bool pressed)
{
    const ui_range_t *g = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int x0, span;
    slider_span(w, &x0, &span);
    int range = g->max - g->min;
    int tx = x0 + (range > 0 ? span * (g->value - g->min) / range : 0);
    int cy = w->r.y + w->r.h / 2;
    ui_fb_rect(x0 + SLIDER_THUMB_W / 2, cy - 2, span, 5, ui_role(UI_ROLE_FRAME));
    if (tx > x0) {
        ui_fb_fill_rect(x0 + SLIDER_THUMB_W / 2, cy - 2, tx - x0, 5, ui_role(UI_ROLE_FRAME));
    }
    ui_rect_t th = {(int16_t)tx, w->r.y, SLIDER_THUMB_W, w->r.h};
    ui_fill_round_rect(th, 2, ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
    ui_draw_round_rect(th, 2, ui_role(UI_ROLE_FRAME));
    ui_fb_vline(tx + SLIDER_THUMB_W / 2, w->r.y + 3, w->r.h - 6,
                ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME));
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

static void draw_progress(ui_widget_t *w)
{
    const ui_range_t *g = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FRAME));
    int range = g->max - g->min, inner = w->r.w - 4;
    int fill = range > 0 ? inner * (g->value - g->min) / range : 0;
    if (fill > 0 && w->r.h > 4) {
        ui_fb_fill_rect(w->r.x + 2, w->r.y + 2, fill, w->r.h - 4, ui_role(UI_ROLE_SELECT_BG));
    }
}

static void draw_stepper(ui_widget_t *w, int part)
{
    const ui_range_t *g = w->data;
    const ui_font_t *fn = wfont(w);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int aw = STEPPER_ARROW_W, tw = w->r.w - aw - 2;
    char num[8];
    int v = g->value, n = 0;
    char tmp[8];
    bool neg = v < 0;
    unsigned u = neg ? (unsigned)-v : (unsigned)v;
    do {
        tmp[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u && n < 6);
    int k = 0;
    if (neg) {
        num[k++] = '-';
    }
    while (n) {
        num[k++] = tmp[--n];
    }
    num[k] = '\0';
    ui_draw_dotted_hline(w->r.x, w->r.y + w->r.h - 1, tw, ui_role(UI_ROLE_FIELD_LINE));
    int x = w->r.x + tw - 2 - ui_text_width(fn, num);
    ui_text_draw(fn, x, ui_text_center_y(fn, w->r.y, w->r.h), num, ui_role(UI_ROLE_FIELD_TEXT));
    int ax = w->r.x + w->r.w - aw, half = w->r.h / 2;
    for (int i = 0; i < 2; i++) {
        bool down = i == 1, lit = part == (down ? PART_DOWN : PART_UP);
        bool can = down ? g->value > g->min : g->value < g->max;
        int y = w->r.y + (down ? half : 0), h = down ? w->r.h - half : half;
        ui_fb_fill_rect(ax, y, aw, h, ui_role(lit ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
        ui_color_t c = ui_role(lit   ? UI_ROLE_SELECT_TEXT
                               : can ? UI_ROLE_FRAME
                                     : UI_ROLE_SCROLL_TRACK);
        int ay = y + (h - 4) / 2;
        if (down) {
            ui_draw_arrow_down(ax + 2, ay, 7, c);
        } else {
            ui_draw_arrow_up(ax + 2, ay, 7, c);
        }
        if (!can && !lit) {
            ui_fb_fill_dither(ax + 2, ay, 7, 4, ui_role(UI_ROLE_FORM_BG));
        }
    }
    ui_fb_rect(ax, w->r.y, aw, w->r.h, ui_role(UI_ROLE_FRAME));
    ui_fb_hline(ax, w->r.y + half, aw, ui_role(UI_ROLE_FRAME));
    if (w->flags & UI_F_DISABLED) {
        gray_out(w->r);
    }
}

/* Tab i's left edge and width: equal shares of the widget's width. */
static void tab_span(const ui_widget_t *w, int i, int *x, int *width)
{
    const ui_list_t *l = w->data;
    int n = l && l->count > 0 ? l->count : 1;
    *x = w->r.x + w->r.w * i / n;
    *width = w->r.x + w->r.w * (i + 1) / n - *x;
}

static int tab_at(const ui_widget_t *w, int x)
{
    const ui_list_t *l = w->data;
    for (int i = 0; l && i < l->count; i++) {
        int tx, tw;
        tab_span(w, i, &tx, &tw);
        if (x >= tx && x < tx + tw) {
            return i;
        }
    }
    return -1;
}

static void draw_tabs(ui_widget_t *w, int pressed_tab)
{
    const ui_list_t *l = w->data;
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    int base = w->r.y + w->r.h - 1;
    ui_fb_hline(w->r.x, base, w->r.w, fr);
    for (int i = 0; l && i < l->count; i++) {
        int tx, tw;
        tab_span(w, i, &tx, &tw);
        bool sel = i == l->sel, lit = i == pressed_tab;
        int top = w->r.y + (sel ? 0 : 2);
        if (lit) {
            ui_fb_fill_rect(tx + 1, top + 1, tw - 2, base - top - 1, ui_role(UI_ROLE_SELECT_BG));
        }
        ui_fb_hline(tx + 2, top, tw - 4, fr);
        ui_fb_set_pixel(tx + 1, top + 1, fr);
        ui_fb_set_pixel(tx + tw - 2, top + 1, fr);
        ui_fb_vline(tx, top + 2, base - top - 1, fr);
        ui_fb_vline(tx + tw - 1, top + 2, base - top - 1, fr);
        if (sel) {
            ui_fb_hline(tx + 1, base, tw - 2, ui_role(UI_ROLE_FORM_BG)); /* open to the page */
        }
        const ui_font_t *fn = sel ? &ui_font_bold : wfont(w);
        ui_rect_t in = {(int16_t)(tx + 2), (int16_t)top, (int16_t)(tw - 4), (int16_t)(base - top)};
        ui_draw_text_centered(fn, in, l->items[i],
                              ui_role(lit ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT));
    }
}

static void draw_bitmap(ui_widget_t *w)
{
    const ui_bitmap_t *b = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    if (b && b->bits) {
        int bw = b->w < w->r.w ? b->w : w->r.w, bh = b->h < w->r.h ? b->h : w->r.h;
        ui_fb_bitmap(w->r.x + (w->r.w - bw) / 2, w->r.y + (w->r.h - bh) / 2, b->bits, bw, bh,
                     b->stride, ui_role(UI_ROLE_TEXT));
    }
}

int ui_range_set(ui_form_t *f, uint16_t id, int value)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || !w->data ||
        (w->kind != UI_SLIDER && w->kind != UI_PROGRESS && w->kind != UI_STEPPER)) {
        return value;
    }
    ui_range_t *g = w->data;
    g->value = (int16_t)range_clamp(g, value);
    draw_widget(f, w, false);
    return g->value;
}

/* Slider at pen x: moves the thumb's centre under the pen; posts a change. */
static void slider_pen(ui_form_t *f, ui_widget_t *w, int x)
{
    ui_range_t *g = w->data;
    int x0, span;
    slider_span(w, &x0, &span);
    int pos = clampi(x - x0 - SLIDER_THUMB_W / 2, 0, span);
    int v = range_clamp(g, g->min + ((g->max - g->min) * pos + span / 2) / span);
    if (v != g->value) {
        g->value = (int16_t)v;
        evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
    }
    draw_widget(f, w, true);
}

static void stepper_step(ui_widget_t *w, int part)
{
    ui_range_t *g = w->data;
    int step = g->step > 0 ? g->step : 1;
    int v = range_clamp(g, g->value + (part == PART_UP ? step : -step));
    if (v != g->value) {
        g->value = (int16_t)v;
        evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
    }
    draw_stepper(w, part);
}

static void draw_widget(ui_form_t *f, ui_widget_t *w, bool pressed)
{
    if (!visible(w)) {
        return;
    }
    switch (w->kind) {
    case UI_LABEL:
        draw_label(w);
        break;
    case UI_BUTTON:
    case UI_REPEAT:
        draw_button(w, pressed);
        break;
    case UI_PUSH:
        draw_push(w, pressed);
        break;
    case UI_CHECK:
        draw_check(w, pressed);
        break;
    case UI_POPUP:
        draw_popup(w, pressed);
        break;
    case UI_FIELD:
        draw_field(f, w);
        break;
    case UI_SCROLL:
        draw_scroll(w);
        break;
    case UI_LIST:
        draw_list(w);
        break;
    case UI_TABLE:
        draw_table(w);
        break;
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        if (g && g->draw) {
            g->draw(w);
        }
        break;
    }
    case UI_SELECTOR:
        draw_selector(w, pressed);
        break;
    case UI_SLIDER:
        draw_slider(w, pressed);
        break;
    case UI_PROGRESS:
        draw_progress(w);
        break;
    case UI_STEPPER:
        draw_stepper(w, PART_NONE);
        break;
    case UI_TABS:
        draw_tabs(w, -1);
        break;
    case UI_BITMAP:
        draw_bitmap(w);
        break;
    default:
        break;
    }
}

ui_rect_t ui_anchor_rect(ui_rect_t r, unsigned anchor)
{
    return ui_anchor_move(r, anchor, ui_app_width() - UI_DESIGN_W, ui_app_height() - UI_DESIGN_H);
}

ui_rect_t ui_anchor_move(ui_rect_t r, unsigned anchor, int dx, int dy)
{
    if (anchor & UI_A_RIGHT) {
        r.x = (int16_t)(r.x + dx);
    } else if (anchor & UI_A_HCENTER) {
        r.x = (int16_t)(r.x + dx / 2);
    }
    if (anchor & UI_A_BOTTOM) {
        r.y = (int16_t)(r.y + dy);
    } else if (anchor & UI_A_VCENTER) {
        r.y = (int16_t)(r.y + dy / 2);
    }
    if (anchor & UI_A_WIDE) {
        r.w = (int16_t)(r.w + dx);
    }
    if (anchor & UI_A_TALL) {
        r.h = (int16_t)(r.h + dy);
    }
    return r;
}

void ui_form_set_widgets(ui_form_t *f, ui_widget_t *widgets)
{
    f->widgets = widgets;
    f->laid_w = f->laid_h = 0;
}

void ui_form_layout(ui_form_t *f)
{
    int w = ui_app_width(), h = ui_app_height();
    if (f->laid_w == w && f->laid_h == h) {
        return;
    }
    /* Widgets are where the last layout put them (the design, the first time). */
    int dx = w - (f->laid_w ? f->laid_w : UI_DESIGN_W);
    int dy = h - (f->laid_h ? f->laid_h : UI_DESIGN_H);
    for (int i = 0; i < f->count && (dx || dy); i++) {
        ui_widget_t *wd = &f->widgets[i];
        wd->r = ui_anchor_move(wd->r, wd->anchor, dx, dy);
    }
    f->laid_w = (int16_t)w;
    f->laid_h = (int16_t)h;
}

void ui_form_draw(ui_form_t *f)
{
    ui_form_layout(f);
    ui_fb_set_clip(NULL);
    ui_fb_fill_rect(0, 0, ui_fb_width(), ui_app_height(), ui_role(UI_ROLE_FORM_BG));
    if (f->title) {
        ui_draw_title(f->title);
    }
    f->track = -1;
    for (int i = 0; i < f->count; i++) {
        draw_widget(f, &f->widgets[i], false);
    }
    ui_form_sync_scrollbars(f);
    if (f->draw) {
        f->draw(f);
    }
}

/* ---- Widget access --------------------------------------------------------------------- */

ui_widget_t *ui_form_get(ui_form_t *f, uint16_t id)
{
    for (int i = 0; i < f->count; i++) {
        if (f->widgets[i].id == id) {
            return &f->widgets[i];
        }
    }
    return NULL;
}

void ui_form_draw_widget(ui_form_t *f, uint16_t id)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (w) {
        draw_widget(f, w, false);
    }
}

void ui_form_show(ui_form_t *f, uint16_t id, bool show)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w) {
        return;
    }
    if (show) {
        w->flags &= (uint8_t)~UI_F_HIDDEN;
        draw_widget(f, w, false);
    } else {
        w->flags |= UI_F_HIDDEN;
        ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    }
}

void ui_form_set_on(ui_form_t *f, uint16_t id, bool on)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w) {
        return;
    }
    if (on && w->kind == UI_PUSH && w->group) {
        for (int i = 0; i < f->count; i++) {
            ui_widget_t *o = &f->widgets[i];
            if (o != w && o->kind == UI_PUSH && o->group == w->group && (o->flags & UI_F_ON)) {
                o->flags &= (uint8_t)~UI_F_ON;
                draw_widget(f, o, false);
            }
        }
    }
    if (on) {
        w->flags |= UI_F_ON;
    } else {
        w->flags &= (uint8_t)~UI_F_ON;
    }
    draw_widget(f, w, false);
}

bool ui_form_is_on(ui_form_t *f, uint16_t id)
{
    ui_widget_t *w = ui_form_get(f, id);
    return w && (w->flags & UI_F_ON);
}

void ui_form_set_text(ui_form_t *f, uint16_t id, const char *text)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (w) {
        w->text = text;
        draw_widget(f, w, false);
    }
}

void ui_form_set_focus(ui_form_t *f, uint16_t id)
{
    uint16_t old = f->focus;
    f->focus = id;
    if (old && old != id) {
        ui_form_draw_widget(f, old);
    }
    if (id) {
        ui_form_draw_widget(f, id);
    }
}

/* ---- Scroll bars and links ------------------------------------------------------------- */

void ui_scroll_set(ui_form_t *f, uint16_t id, int value, int min, int max, int page)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_SCROLL) {
        return;
    }
    ui_scroll_t *s = w->data;
    if (max < min) {
        max = min;
    }
    s->min = (int16_t)min;
    s->max = (int16_t)max;
    s->value = (int16_t)clampi(value, min, max);
    s->page = (int16_t)(page > 0 ? page : 1);
    draw_widget(f, w, false);
}

/* After a field or table scrolls, update the scroll bar linked to it. */
static void sync_field_scroll(ui_form_t *f, ui_widget_t *w)
{
    ui_field_t *fd = w->data;
    if (!fd->scroll_id) {
        return;
    }
    int n = field_layout(w), vis = field_visible_lines(w);
    ui_scroll_set(f, fd->scroll_id, fd->top, 0, n - vis, vis > 1 ? vis - 1 : 1);
}

static void sync_table_scroll(ui_form_t *f, ui_widget_t *w)
{
    ui_table_t *t = w->data;
    if (!t->scroll_id) {
        return;
    }
    int vis = ui_table_visible_rows(w);
    ui_scroll_set(f, t->scroll_id, t->top, 0, t->rows - vis, vis > 1 ? vis - 1 : 1);
}

/* A scroll bar moved: scroll whatever field or table is linked to it. */
static void scroll_linked(ui_form_t *f, ui_widget_t *sb)
{
    const ui_scroll_t *s = sb->data;
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_FIELD && ((ui_field_t *)w->data)->scroll_id == sb->id) {
            ui_field_t *fd = w->data;
            fd->top = (uint16_t)s->value;
            /* Keep the cursor inside the visible lines so drawing does not scroll back. */
            int n = field_layout(w), vis = field_visible_lines(w);
            int cl = cursor_line(fd, n);
            if (cl < fd->top) {
                fd->cursor = s_ls[fd->top];
            } else if (cl >= fd->top + vis) {
                int last = fd->top + vis - 1;
                fd->cursor = (uint16_t)(s_ls[last] + line_len(fd, last));
            }
            draw_widget(f, w, false);
        } else if (w->kind == UI_TABLE && ((ui_table_t *)w->data)->scroll_id == sb->id) {
            ((ui_table_t *)w->data)->top = s->value;
            draw_widget(f, w, false);
        }
    }
}

static void scroll_step(ui_form_t *f, ui_widget_t *w, int delta)
{
    ui_scroll_t *s = w->data;
    int v = clampi(s->value + delta, s->min, s->max);
    if (v == s->value) {
        return;
    }
    s->value = (int16_t)v;
    draw_widget(f, w, false);
    scroll_linked(f, w);
    evt_post_ctl(EVT_SCL_CHANGED, w->id, v);
}

/* ---- Fields ---------------------------------------------------------------------------- */

void ui_field_set_text(ui_form_t *f, uint16_t id, const char *text)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_FIELD) {
        return;
    }
    ui_field_t *fd = w->data;
    size_t n = strlen(text);
    if (n >= fd->cap) {
        n = fd->cap - 1u;
    }
    memcpy(fd->buf, text, n);
    fd->buf[n] = '\0';
    fd->len = (uint16_t)n;
    fd->cursor = (uint16_t)n;
    fd->top = 0;
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
}

bool ui_field_insert(ui_form_t *f, uint16_t id, unsigned ch)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_FIELD) {
        return false;
    }
    ui_field_t *fd = w->data;
    if (!fd->editable) {
        return false;
    }
    fd->len = (uint16_t)strlen(fd->buf);
    if (fd->cursor > fd->len) {
        fd->cursor = fd->len;
    }
    if (ch == '\b') {
        if (fd->cursor == 0) {
            return false;
        }
        memmove(fd->buf + fd->cursor - 1, fd->buf + fd->cursor, fd->len - fd->cursor + 1u);
        fd->cursor--;
        fd->len--;
    } else {
        if ((ch == '\n' && !fd->multiline) || ch > 0xFF || (ch < ' ' && ch != '\n')) {
            return false;
        }
        if (fd->len + 1u >= fd->cap) {
            return false; /* full */
        }
        memmove(fd->buf + fd->cursor + 1, fd->buf + fd->cursor, fd->len - fd->cursor + 1u);
        fd->buf[fd->cursor++] = (char)ch;
        fd->len++;
    }
    draw_widget(f, w, false);
    sync_field_scroll(f, w);
    evt_post_ctl(EVT_FLD_CHANGED, w->id, 0);
    return true;
}

/* Puts the cursor at the character nearest to the pen. */
static void field_tap(ui_form_t *f, ui_widget_t *w, int px, int py)
{
    ui_field_t *fd = w->data;
    const ui_font_t *fn = wfont(w);
    int n = field_layout(w);
    int line = fd->top + (py - w->r.y) / fn->line_height;
    line = clampi(line, 0, n - 1);
    const char *s = fd->buf + s_ls[line];
    int len = line_len(fd, line);
    int best = len;
    for (int k = 0; k < len; k++) {
        int left = ui_text_width_n(fn, s, k);
        int right = ui_text_width_n(fn, s, k + 1);
        if (px - (w->r.x + 1) < (left + right) / 2) {
            best = k;
            break;
        }
    }
    fd->cursor = (uint16_t)(s_ls[line] + best);
    if (f->focus != w->id) {
        ui_form_set_focus(f, w->id);
    } else {
        draw_widget(f, w, false);
    }
}

/* ---- Pen tracking ---------------------------------------------------------------------- */

static int hit_widget(ui_form_t *f, int x, int y)
{
    for (int i = f->count - 1; i >= 0; i--) {
        ui_widget_t *w = &f->widgets[i];
        bool inert = w->kind == UI_LABEL || w->kind == UI_PROGRESS || w->kind == UI_BITMAP;
        if (visible(w) && !inert && ui_rect_contains(&w->r, x, y)) {
            return i;
        }
    }
    return -1;
}

static int scroll_part(const ui_widget_t *w, int y)
{
    int ty, th, tby, tbh;
    scroll_geometry(w, &ty, &th, &tby, &tbh);
    if (y < ty) {
        return PART_UP;
    }
    if (y >= ty + th) {
        return PART_DOWN;
    }
    if (y < tby) {
        return PART_PAGE_UP;
    }
    if (y >= tby + tbh) {
        return PART_PAGE_DOWN;
    }
    return PART_THUMB;
}

static void scroll_do_part(ui_form_t *f, ui_widget_t *w, int part)
{
    const ui_scroll_t *s = w->data;
    int page = s->page > 0 ? s->page : 1;
    switch (part) {
    case PART_UP:
        scroll_step(f, w, -1);
        break;
    case PART_DOWN:
        scroll_step(f, w, 1);
        break;
    case PART_PAGE_UP:
        scroll_step(f, w, -page);
        break;
    case PART_PAGE_DOWN:
        scroll_step(f, w, page);
        break;
    default:
        break;
    }
}

static void scroll_drag(ui_form_t *f, ui_widget_t *w, int y)
{
    ui_scroll_t *s = w->data;
    int ty, th, tby, tbh;
    scroll_geometry(w, &ty, &th, &tby, &tbh);
    int span = th - tbh;
    if (span <= 0) {
        return;
    }
    /* track_part holds the pen's offset into the thumb, plus PART_THUMB * 1000. */
    int grab = f->track_part - PART_THUMB * 1000;
    int pos = clampi(y - grab - ty, 0, span);
    int v = s->min + (pos * (s->max - s->min) + span / 2) / span;
    scroll_step(f, w, v - s->value);
}

int ui_list_row_at(const ui_widget_t *w, int x, int y)
{
    const ui_list_t *l = w->data;
    int lh = wfont(w)->line_height;
    int vis = ui_list_visible_rows(w);
    int i = (y - w->r.y - 1) / lh;
    if (y < w->r.y + 1 || i >= vis) {
        return -1;
    }
    if (x >= w->r.x + w->r.w - 12) {
        if (i == 0 && l->top > 0) {
            return LIST_ARROW_UP;
        }
        if (i == vis - 1 && l->top + vis < l->count) {
            return LIST_ARROW_DOWN;
        }
    }
    int idx = l->top + i;
    return idx < l->count ? idx : -1;
}

void ui_list_set_sel(ui_form_t *f, uint16_t id, int sel)
{
    ui_widget_t *w = ui_form_get(f, id);
    if (!w || w->kind != UI_LIST) {
        return;
    }
    ui_list_t *l = w->data;
    int vis = ui_list_visible_rows(w);
    l->sel = (int16_t)clampi(sel, -1, l->count - 1);
    if (l->sel >= 0 && l->sel < l->top) {
        l->top = l->sel;
    } else if (l->sel >= l->top + vis) {
        l->top = (int16_t)(l->sel - vis + 1);
    }
    draw_widget(f, w, false);
}

void ui_list_scroll(ui_widget_t *w, int dir)
{
    ui_list_t *l = w->data;
    int vis = ui_list_visible_rows(w);
    int step = vis > 1 ? vis - 1 : 1;
    l->top = (int16_t)clampi(l->top + dir * step, 0, l->count > vis ? l->count - vis : 0);
    draw_list(w);
}

static void table_cell_at(const ui_widget_t *w, int x, int y, int *row, int *col)
{
    const ui_table_t *t = w->data;
    *row = -1;
    *col = -1;
    if (!t->row_h) {
        return;
    }
    int r = t->top + (y - w->r.y) / t->row_h;
    if (r >= t->rows) {
        return;
    }
    for (int c = 0; c < t->cols; c++) {
        int cw;
        int cx = table_col_x(w, c, &cw);
        if (x >= cx && x < cx + cw) {
            *row = r;
            *col = c;
            return;
        }
    }
}

static void post_table(uint16_t id, int row, int col)
{
    evt_t e = {.type = EVT_TBL_SELECT};
    e.ctl.id = id;
    e.ctl.value = (int16_t)row;
    e.ctl.col = (int16_t)col;
    evt_post(&e);
}

/* Opens the popup list of a trigger and applies the choice. */
static void popup_open(ui_form_t *f, ui_widget_t *w)
{
    ui_list_t *l = w->data;
    if (!l || l->count == 0) {
        return;
    }
    int width = 0;
    for (int i = 0; i < l->count; i++) {
        int tw = ui_text_width(wfont(w), l->items[i]);
        width = tw > width ? tw : width;
    }
    width += 18;
    int x = w->r.x;
    if (x + width > ui_fb_width() - 2) {
        x = ui_fb_width() - 2 - width;
    }
    int choice = ui_popup_list(l, ui_rect(x < 0 ? 0 : x, w->r.y, width, 0), 10);
    if (choice >= 0) {
        l->sel = (int16_t)choice;
        w->text = l->items[choice];
        evt_post_ctl(EVT_POPUP_SELECT, w->id, choice);
    }
    draw_widget(f, w, false);
}

static bool pen_down(ui_form_t *f, int x, int y)
{
    /* Tapping the title tab opens the menu bar. */
    if (f->menu && f->title && y < UI_TITLE_H && x < ui_text_width(&ui_font_bold, f->title) + 12) {
        uint16_t cmd = ui_menu_run(f->menu, &f->last_menu);
        if (cmd) {
            evt_post_ctl(EVT_MENU, cmd, 0);
        }
        return true;
    }

    int i = hit_widget(f, x, y);
    if (i < 0) {
        return false;
    }
    ui_widget_t *w = &f->widgets[i];
    if (w->flags & UI_F_DISABLED) {
        return true;
    }
    f->track = (int16_t)i;
    f->track_inside = true;
    f->track_part = PART_NONE;

    switch (w->kind) {
    case UI_BUTTON:
    case UI_PUSH:
    case UI_CHECK:
    case UI_POPUP:
    case UI_SELECTOR:
        draw_widget(f, w, true);
        break;
    case UI_REPEAT:
        draw_widget(f, w, true);
        evt_post_ctl(EVT_CTL_REPEAT, w->id, 1);
        os_set_timeout(REPEAT_FIRST);
        break;
    case UI_SLIDER:
        if (w->data) {
            slider_pen(f, w, x);
        }
        break;
    case UI_STEPPER:
        if (w->data && x >= w->r.x + w->r.w - STEPPER_ARROW_W) {
            f->track_part = y < w->r.y + w->r.h / 2 ? PART_UP : PART_DOWN;
            stepper_step(w, f->track_part);
            os_set_timeout(REPEAT_FIRST);
        } else {
            f->track = -1; /* the number itself is inert */
        }
        break;
    case UI_TABS:
        f->track_part = (int16_t)tab_at(w, x);
        draw_tabs(w, f->track_part);
        break;
    case UI_FIELD:
        field_tap(f, w, x, y);
        break;
    case UI_SCROLL: {
        int part = scroll_part(w, y);
        if (part == PART_THUMB) {
            int ty, th, tby, tbh;
            scroll_geometry(w, &ty, &th, &tby, &tbh);
            f->track_part = (int16_t)(PART_THUMB * 1000 + (y - tby));
        } else {
            f->track_part = (int16_t)part;
            scroll_do_part(f, w, part);
            os_set_timeout(REPEAT_FIRST);
        }
        break;
    }
    case UI_LIST: {
        int row = ui_list_row_at(w, x, y);
        f->track_part = (int16_t)row;
        if (row == LIST_ARROW_UP || row == LIST_ARROW_DOWN) {
            ui_list_scroll(w, row == LIST_ARROW_UP ? -1 : 1);
            f->track = -1;
        } else {
            ui_list_draw_rows(w, row);
        }
        break;
    }
    case UI_TABLE: {
        int row, col;
        table_cell_at(w, x, y, &row, &col);
        f->track_part = (int16_t)(row < 0 ? -1 : row * 64 + col);
        break;
    }
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        evt_t e = {.type = EVT_PEN_DOWN};
        e.pen.x = (int16_t)x;
        e.pen.y = (int16_t)y;
        if (g && g->handle) {
            g->handle(w, &e);
        }
        break;
    }
    default:
        break;
    }
    return true;
}

static void pen_move(ui_form_t *f, int x, int y)
{
    ui_widget_t *w = &f->widgets[f->track];
    bool inside = ui_rect_contains(&w->r, x, y);
    switch (w->kind) {
    case UI_BUTTON:
    case UI_REPEAT:
    case UI_PUSH:
    case UI_CHECK:
    case UI_POPUP:
    case UI_SELECTOR:
        if (inside != f->track_inside) {
            draw_widget(f, w, inside);
        }
        break;
    case UI_SLIDER:
        slider_pen(f, w, x);
        break;
    case UI_STEPPER:
        if (inside != f->track_inside) {
            draw_stepper(w, inside ? f->track_part : PART_NONE);
        }
        break;
    case UI_TABS: {
        int t = inside ? tab_at(w, x) : -1;
        if (t != f->track_part) {
            f->track_part = (int16_t)t;
            draw_tabs(w, t);
        }
        break;
    }
    case UI_SCROLL:
        if (f->track_part >= PART_THUMB * 1000) {
            scroll_drag(f, w, y);
        }
        break;
    case UI_LIST: {
        int row = inside ? ui_list_row_at(w, x, y) : -1;
        if (row < -1) {
            row = -1;
        }
        if (row != f->track_part) {
            f->track_part = (int16_t)row;
            ui_list_draw_rows(w, row);
        }
        break;
    }
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        evt_t e = {.type = EVT_PEN_MOVE};
        e.pen.x = (int16_t)x;
        e.pen.y = (int16_t)y;
        if (g && g->handle) {
            g->handle(w, &e);
        }
        break;
    }
    default:
        break;
    }
    f->track_inside = inside;
}

static void pen_up(ui_form_t *f, int x, int y)
{
    ui_widget_t *w = &f->widgets[f->track];
    bool inside = ui_rect_contains(&w->r, x, y);
    f->track = -1;
    switch (w->kind) {
    case UI_BUTTON:
        draw_widget(f, w, false);
        if (inside) {
            evt_post_ctl(EVT_CTL_SELECT, w->id, 0);
        }
        break;
    case UI_REPEAT:
        draw_widget(f, w, false);
        break;
    case UI_SELECTOR:
        draw_widget(f, w, false);
        if (inside) {
            evt_post_ctl(EVT_CTL_SELECT, w->id, 0);
        }
        break;
    case UI_SLIDER:
        draw_widget(f, w, false);
        break;
    case UI_STEPPER:
        draw_stepper(w, PART_NONE);
        break;
    case UI_TABS: {
        ui_list_t *l = w->data;
        int t = inside ? tab_at(w, x) : -1;
        if (t >= 0 && t == f->track_part && l && t != l->sel) {
            l->sel = (int16_t)t;
            evt_post_ctl(EVT_LST_SELECT, w->id, t);
        }
        draw_tabs(w, -1);
        break;
    }
    case UI_PUSH:
        if (inside) {
            ui_form_set_on(f, w->id, true);
            evt_post_ctl(EVT_CTL_SELECT, w->id, 1);
        } else {
            draw_widget(f, w, false);
        }
        break;
    case UI_CHECK:
        if (inside) {
            w->flags ^= UI_F_ON;
            evt_post_ctl(EVT_CTL_SELECT, w->id, (w->flags & UI_F_ON) ? 1 : 0);
        }
        draw_widget(f, w, false);
        break;
    case UI_POPUP:
        draw_widget(f, w, false);
        if (inside) {
            popup_open(f, w);
        }
        break;
    case UI_LIST: {
        ui_list_t *l = w->data;
        int row = inside ? ui_list_row_at(w, x, y) : -1;
        if (row >= 0 && row == f->track_part) {
            l->sel = (int16_t)row;
            evt_post_ctl(EVT_LST_SELECT, w->id, row);
        }
        ui_list_draw_rows(w, l->sel);
        break;
    }
    case UI_TABLE: {
        int row, col;
        table_cell_at(w, x, y, &row, &col);
        if (inside && row >= 0 && row * 64 + col == f->track_part) {
            post_table(w->id, row, col);
        }
        break;
    }
    case UI_GADGET: {
        ui_gadget_t *g = w->data;
        evt_t e = {.type = EVT_PEN_UP};
        e.pen.x = (int16_t)x;
        e.pen.y = (int16_t)y;
        if (g && g->handle) {
            g->handle(w, &e);
        }
        break;
    }
    default:
        break;
    }
}

/* Held repeat button or scroll arrow: fire again. */
static void repeat_tick(ui_form_t *f)
{
    ui_widget_t *w = &f->widgets[f->track];
    if (!f->track_inside) {
        os_set_timeout(REPEAT_NEXT);
        return;
    }
    if (w->kind == UI_REPEAT) {
        evt_post_ctl(EVT_CTL_REPEAT, w->id, 1);
        os_set_timeout(REPEAT_NEXT);
    } else if (w->kind == UI_STEPPER && f->track_part > PART_NONE) {
        stepper_step(w, f->track_part);
        os_set_timeout(REPEAT_NEXT);
    } else if (w->kind == UI_SCROLL && f->track_part > PART_NONE && f->track_part < PART_THUMB) {
        scroll_do_part(f, w, f->track_part);
        os_set_timeout(REPEAT_NEXT);
    }
}

bool ui_form_handle(ui_form_t *f, const evt_t *e)
{
    ui_form_layout(f);
    switch (e->type) {
    case EVT_PEN_DOWN:
        f->track = -1;
        if (e->pen.y >= ui_app_height()) {
            return false;
        }
        return pen_down(f, e->pen.x, e->pen.y);
    case EVT_PEN_MOVE:
        if (f->track >= 0) {
            pen_move(f, e->pen.x, e->pen.y);
            return true;
        }
        return false;
    case EVT_PEN_UP:
        if (f->track >= 0) {
            pen_up(f, e->pen.x, e->pen.y);
            return true;
        }
        return false;
    case EVT_NIL:
        if (f->track >= 0) {
            repeat_tick(f);
            return true;
        }
        return false;
    case EVT_CHAR:
        if (f->focus) {
            ui_field_insert(f, f->focus, e->key.code);
            return true;
        }
        return false;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_MENU && f->menu) {
            uint16_t cmd = ui_menu_run(f->menu, &f->last_menu);
            if (cmd) {
                evt_post_ctl(EVT_MENU, cmd, 0);
            }
            return true;
        }
        if ((e->key.code == KEY_LEFT || e->key.code == KEY_RIGHT) && f->focus) {
            /* Left/Right (a keyboard's arrows) move the cursor in the focused field. */
            ui_widget_t *w = ui_form_get(f, f->focus);
            if (w && w->kind == UI_FIELD) {
                ui_field_t *fd = w->data;
                fd->len = (uint16_t)strlen(fd->buf);
                if (e->key.code == KEY_LEFT && fd->cursor > 0) {
                    fd->cursor--;
                } else if (e->key.code == KEY_RIGHT && fd->cursor < fd->len) {
                    fd->cursor++;
                }
                draw_widget(f, w, false);
                sync_field_scroll(f, w);
                return true;
            }
        }
        return false;
    case EVT_REDRAW:
        ui_form_draw(f);
        return false; /* apps may add their own drawing */
    default:
        return false;
    }
}

void ui_form_sync_scrollbars(ui_form_t *f)
{
    for (int i = 0; i < f->count; i++) {
        ui_widget_t *w = &f->widgets[i];
        if (w->kind == UI_FIELD) {
            sync_field_scroll(f, w);
        } else if (w->kind == UI_TABLE) {
            sync_table_scroll(f, w);
        }
    }
}
