/*
 * form_more.c — the controls of pda.h revision 9: charts, system icons, month calendars,
 * keypads; and the label shapes (badge, rule, group box, seven-segment digits).
 */
#include "ui/form_more.h"

#include <stdio.h>

#include "os/dt.h"
#include "os/tz.h"
#include "ui/draw.h"

static ui_color_t role(ui_role_t r)
{
    return ui_role(r);
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* ---- System icons ---------------------------------------------------------------------- */

void ui_draw_sysicon(int n, int x, int y, int s, ui_color_t c)
{
    if (n < 0 || n >= ui_sysicon_count) {
        return;
    }
    const uint8_t *b = ui_sysicons[n];
    if (s <= 1) {
        ui_fb_bitmap(x, y, b, 16, 16, 2, c);
        return;
    }
    for (int r = 0; r < 16; r++) {
        unsigned row = (unsigned)(b[2 * r] << 8 | b[2 * r + 1]);
        for (int k = 0; k < 16; k++) {
            if (row & (0x8000u >> k)) {
                ui_fb_fill_rect(x + k * s, y + r * s, s, s, c);
            }
        }
    }
}

static void draw_icon(const ui_widget_t *w)
{
    const ui_range_t *g = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    int s = (w->r.w < w->r.h ? w->r.w : w->r.h) / 16;
    s = s < 1 ? 1 : s;
    ui_draw_sysicon(g ? g->value : -1, w->r.x + (w->r.w - 16 * s) / 2,
                    w->r.y + (w->r.h - 16 * s) / 2, s, role(UI_ROLE_TEXT));
}

/* ---- Charts ---------------------------------------------------------------------------- */

static void draw_chart(const ui_widget_t *w)
{
    const ui_chart_t *c = w->data;
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, role(UI_ROLE_FORM_BG));
    if (!c) {
        return;
    }
    int lo = c->min, hi = c->max;
    if (lo >= hi) { /* worked out from the values */
        lo = hi = c->n > 0 ? c->v[0] : 0;
        for (int i = 1; i < c->n; i++) {
            lo = c->v[i] < lo ? c->v[i] : lo;
            hi = c->v[i] > hi ? c->v[i] : hi;
        }
        if (w->style == UI_S_CHART_BAR) { /* bars stand on 0 */
            lo = lo > 0 ? 0 : lo;
            hi = hi < 0 ? 0 : hi;
        }
        if (lo == hi) {
            lo--;
            hi++;
        }
    }
    ui_rect_t p = ui_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2); /* the plot */
    if (w->style != UI_S_CHART_SPARK) {
        const ui_font_t *fn = &ui_font_small;
        char top[12], bot[12];
        snprintf(top, sizeof(top), "%d", hi);
        snprintf(bot, sizeof(bot), "%d", lo);
        int lw = ui_text_width(fn, top);
        int bw = ui_text_width(fn, bot);
        lw = (bw > lw ? bw : lw) + 3;
        ui_color_t tc = role(UI_ROLE_TEXT), fc = role(UI_ROLE_FRAME);
        ui_text_draw(fn, r.x + lw - 3 - ui_text_width(fn, top), r.y, top, tc);
        ui_text_draw(fn, r.x + lw - 3 - ui_text_width(fn, bot), r.y + r.h - fn->line_height, bot,
                     tc);
        int top_y = r.y + (fn->line_height - fn->cap_height) / 2 + 1; /* level with the "hi" */
        p = ui_rect(r.x + lw + 2, top_y, r.w - lw - 3, r.h - 1 - top_y + r.y - 2);
        ui_fb_vline(p.x - 2, r.y, r.h, fc);
        ui_fb_hline(p.x - 2, r.y + r.h - 1, r.w - lw, fc);
        ui_fb_hline(p.x - 4, p.y, 2, fc); /* marks at the top and bottom values */
        ui_fb_hline(p.x - 4, p.y + p.h - 1, 2, fc);
    }
    if (c->n <= 0 || p.w < 2 || p.h < 2) {
        return;
    }
    ui_color_t ink = role(UI_ROLE_ACCENT);
    long span = (long)hi - lo;
#define CY(v) (p.y + p.h - 1 - (int)(((long)clampi((v), lo, hi) - lo) * (p.h - 1) / span))
    if (w->style == UI_S_CHART_BAR) {
        int base = CY(lo < 0 && hi > 0 ? 0 : lo);
        for (int i = 0; i < c->n; i++) {
            int x0 = p.x + (int)((long)i * p.w / c->n),
                x1 = p.x + (int)((long)(i + 1) * p.w / c->n);
            int bw = x1 - x0 - (x1 - x0 >= 3 ? 1 : 0);
            int y = CY(c->v[i]);
            int t = y < base ? y : base, b = y < base ? base : y;
            ui_fb_fill_rect(x0, t, bw < 1 ? 1 : bw, b - t + 1, ink);
        }
        return;
    }
    int px = 0, py = 0;
    for (int i = 0; i < c->n; i++) {
        int x = c->n == 1 ? p.x + p.w / 2 : p.x + (int)((long)i * (p.w - 1) / (c->n - 1));
        int y = CY(c->v[i]);
        if (w->style == UI_S_CHART_DOTS) {
            ui_fb_fill_rect(x - 1, y - 1, 3, 3, ink);
        } else if (i > 0) {
            ui_fb_line(px, py, x, y, ink);
            if (w->style == UI_S_CHART_LINE) { /* twice as thick: easier to see */
                ui_fb_line(px, py - 1, x, y - 1, ink);
            }
        } else if (c->n == 1) {
            ui_fb_fill_rect(x - 1, y - 1, 3, 3, ink);
        }
        px = x;
        py = y;
    }
#undef CY
}

/* ---- Month calendar -------------------------------------------------------------------- */

typedef struct {
    int head_h, days_h, cell_w, cell_h, x0, y0, first, dim, rows;
} month_geo_t;

static month_geo_t month_geo(const ui_widget_t *w)
{
    const ui_month_t *m = w->data;
    month_geo_t g;
    g.head_h = ui_font_bold.line_height + 3;
    g.days_h = ui_font_small.line_height + 2;
    g.first = dt_weekday(m->year, m->month, 1);
    g.dim = dt_days_in_month(m->year, m->month);
    g.rows = (g.first + g.dim + 6) / 7;
    g.cell_w = w->r.w / 7;
    g.cell_h = (w->r.h - g.head_h - g.days_h) / 6; /* the same size for every month */
    g.cell_h = g.cell_h < 8 ? 8 : g.cell_h;
    g.x0 = w->r.x + (w->r.w - 7 * g.cell_w) / 2;
    g.y0 = w->r.y + g.head_h + g.days_h;
    return g;
}

static ui_rect_t day_rect(const month_geo_t *g, int day)
{
    int i = g->first + day - 1;
    return ui_rect(g->x0 + (i % 7) * g->cell_w, g->y0 + (i / 7) * g->cell_h, g->cell_w, g->cell_h);
}

static ui_rect_t arrow_rect(const ui_widget_t *w, bool next)
{
    int aw = 22, h = ui_font_bold.line_height + 1;
    return ui_rect(next ? w->r.x + w->r.w - aw : w->r.x, w->r.y, aw, h);
}

static void draw_month_arrow(const ui_widget_t *w, bool next, bool pressed)
{
    ui_rect_t a = arrow_rect(w, next);
    ui_fb_fill_rect(a.x, a.y, a.w, a.h, role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
    ui_color_t c = role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME);
    int aw = 9, depth = (aw + 1) / 2;
    int x = a.x + (a.w - depth) / 2, y = a.y + (a.h - aw) / 2;
    if (next) {
        ui_draw_arrow_right(x, y, aw, c);
    } else {
        ui_draw_arrow_left(x, y, aw, c);
    }
}

static void draw_day(const ui_widget_t *w, const month_geo_t *g, int day, bool pressed)
{
    const ui_month_t *m = w->data;
    ui_rect_t r = day_rect(g, day);
    bool sel = day == m->day;
    bool inv = sel != pressed;
    ui_fb_fill_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2,
                    role(inv ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
    int ty, tm, td;
    dt_civil_from_days(dt_day_of(tz_now()), &ty, &tm, &td);
    ui_color_t fg = role(inv ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (ty == m->year && tm == m->month && td == day) {
        ui_fb_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2,
                   role(inv ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME));
    }
    char s[4];
    snprintf(s, sizeof(s), "%d", day & 63);
    bool marked = (m->marks >> (day - 1)) & 1u;
    const ui_font_t *fn = marked ? &ui_font_bold : &ui_font_std;
    ui_draw_text_centered(fn, ui_rect(r.x, r.y, r.w, r.h - (marked ? 2 : 0)), s, fg);
    if (marked) { /* bold, with a bar under it */
        ui_fb_fill_rect(r.x + r.w / 2 - 3, r.y + r.h - 4, 6, 2, fg);
    }
}

static void draw_month(const ui_widget_t *w, int part)
{
    const ui_month_t *m = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    if (!m || m->month < 1 || m->month > 12) {
        return;
    }
    month_geo_t g = month_geo(w);
    char head[24];
    snprintf(head, sizeof(head), "%s %d", dt_month_names[m->month - 1], m->year);
    ui_draw_text_centered(&ui_font_bold,
                          ui_rect(w->r.x, w->r.y, w->r.w, ui_font_bold.line_height + 1), head,
                          role(UI_ROLE_TEXT));
    draw_month_arrow(w, false, part == UI_MORE_PREV);
    draw_month_arrow(w, true, part == UI_MORE_NEXT);
    static const char *const names = "SMTWTFS";
    int dy = w->r.y + g.head_h;
    for (int c = 0; c < 7; c++) {
        char s[2] = {names[c], 0};
        ui_draw_text_centered(&ui_font_small,
                              ui_rect(g.x0 + c * g.cell_w, dy, g.cell_w, g.days_h - 2), s,
                              role(UI_ROLE_TEXT));
    }
    ui_fb_hline(g.x0, dy + g.days_h - 2, 7 * g.cell_w, role(UI_ROLE_FRAME));
    for (int d = 1; d <= g.dim; d++) {
        draw_day(w, &g, d, d == part);
    }
}

static int month_part(const ui_widget_t *w, int x, int y)
{
    const ui_month_t *m = w->data;
    if (!m) {
        return UI_MORE_NONE;
    }
    ui_rect_t a = arrow_rect(w, false), b = arrow_rect(w, true);
    if (ui_rect_contains(&a, x, y)) {
        return UI_MORE_PREV;
    }
    if (ui_rect_contains(&b, x, y)) {
        return UI_MORE_NEXT;
    }
    month_geo_t g = month_geo(w);
    for (int d = 1; d <= g.dim; d++) {
        ui_rect_t r = day_rect(&g, d);
        if (ui_rect_contains(&r, x, y)) {
            return d;
        }
    }
    return UI_MORE_NONE;
}

static void month_tap(ui_widget_t *w, int part)
{
    ui_month_t *m = w->data;
    if (part > 0) {
        m->day = (int8_t)part;
        evt_post_ctl(EVT_CTL_SELECT, w->id, part);
        return;
    }
    int mo = m->month + (part == UI_MORE_NEXT ? 1 : -1), yr = m->year;
    if (mo < 1) {
        mo = 12;
        yr--;
    } else if (mo > 12) {
        mo = 1;
        yr++;
    }
    if (yr < 1970 || yr > 2099) {
        return;
    }
    m->year = (int16_t)yr;
    m->month = (int8_t)mo;
    int dim = dt_days_in_month(yr, mo);
    m->day = (int8_t)(m->day > dim ? dim : m->day);
    m->marks = 0; /* the app marks the new month's days */
    evt_post_ctl(EVT_CTL_SELECT, w->id, 0);
}

/* ---- Keypad ---------------------------------------------------------------------------- */

/* Each layout: columns, rows, and the keys row by row ('\b' delete; several '\b' in a row
 * make one wide key). */
typedef struct {
    int cols, rows;
    const char *keys;
} keypad_layout_t;

static const keypad_layout_t k_layouts[] = {
    {3, 4, "789456123.0\b"},
    {3, 4, "123456789*0#"},
    {6, 3, "0123456789ABCDEF\b\b"},
};

static const keypad_layout_t *layout_of(const ui_widget_t *w)
{
    return &k_layouts[w->style < 3 ? w->style : 0];
}

/* Key `k`'s rectangle, merged with the delete keys beside it. */
static ui_rect_t key_rect(const ui_widget_t *w, int k, int *span)
{
    const keypad_layout_t *l = layout_of(w);
    int col = k % l->cols, row = k / l->cols, n = 1;
    while (l->keys[k] == '\b' && col + n < l->cols && l->keys[k + n] == '\b') {
        n++;
    }
    if (span) {
        *span = n;
    }
    int x0 = w->r.x + (int)((long)col * (w->r.w + 2) / l->cols);
    int x1 = w->r.x + (int)((long)(col + n) * (w->r.w + 2) / l->cols) - 2;
    int y0 = w->r.y + (int)((long)row * (w->r.h + 2) / l->rows);
    int y1 = w->r.y + (int)((long)(row + 1) * (w->r.h + 2) / l->rows) - 2;
    return ui_rect(x0, y0, x1 - x0, y1 - y0);
}

static void draw_delete(ui_rect_t r, ui_color_t c)
{
    /* A left-pointing tag with a cross in it. */
    int h = 11, bw = 14, x = r.x + (r.w - bw - h / 2) / 2, y = r.y + (r.h - h) / 2;
    for (int i = 0; i <= h / 2; i++) { /* the point */
        ui_fb_vline(x + i, y + h / 2 - i, 2 * i + 1, c);
    }
    ui_fb_fill_rect(x + h / 2 + 1, y, bw, h, c);
    ui_color_t bg =
        ui_role(UI_ROLE_FORM_BG) == c ? ui_role(UI_ROLE_TEXT) : ui_role(UI_ROLE_FORM_BG);
    int cx = x + h / 2 + 1 + bw / 2, cy = y + h / 2;
    for (int d = -2; d <= 2; d++) {
        ui_fb_set_pixel(cx + d, cy + d, bg);
        ui_fb_set_pixel(cx + d, cy - d, bg);
        ui_fb_set_pixel(cx + d + 1, cy + d, bg);
        ui_fb_set_pixel(cx + d + 1, cy - d, bg);
    }
}

static void draw_keypad(const ui_widget_t *w, int part)
{
    const keypad_layout_t *l = layout_of(w);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    const ui_font_t *fn = w->font ? w->font : &ui_font_bold;
    int n = l->cols * l->rows;
    for (int k = 0; k < n; k++) {
        int span = 1;
        if (k % l->cols && l->keys[k] == '\b' && l->keys[k - 1] == '\b') {
            continue; /* part of the wide key before it */
        }
        ui_rect_t r = key_rect(w, k, &span);
        bool down = k == part;
        if (down) {
            ui_fill_round_rect(r, 3, role(UI_ROLE_SELECT_BG));
        } else {
            ui_fb_fill_rect(r.x, r.y, r.w, r.h, role(UI_ROLE_FORM_BG));
            ui_draw_round_rect(r, 3, role(UI_ROLE_FRAME));
        }
        ui_color_t fg = role(down ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
        if (l->keys[k] == '\b') {
            draw_delete(r, fg);
        } else {
            char s[2] = {l->keys[k], 0};
            ui_draw_text_centered(fn, r, s, fg);
        }
    }
}

static int keypad_part(const ui_widget_t *w, int x, int y)
{
    const keypad_layout_t *l = layout_of(w);
    for (int k = 0; k < l->cols * l->rows; k++) {
        int span = 1;
        ui_rect_t r = key_rect(w, k, &span);
        if (ui_rect_contains(&r, x, y)) {
            return k;
        }
        k += span - 1;
    }
    return UI_MORE_NONE;
}

static void keypad_tap(ui_widget_t *w, int part)
{
    const keypad_layout_t *l = layout_of(w);
    if (part < 0 || part >= l->cols * l->rows) {
        return;
    }
    evt_t e = {.type = EVT_CHAR};
    e.key.code = (uint16_t)(unsigned char)l->keys[part];
    evt_post(&e);
}

/* ---- The new kinds --------------------------------------------------------------------- */

void ui_more_draw(ui_widget_t *w, int part)
{
    switch (w->kind) {
    case UI_CHART:
        draw_chart(w);
        break;
    case UI_ICON:
        draw_icon(w);
        break;
    case UI_MONTH:
        draw_month(w, part);
        break;
    case UI_KEYPAD:
        draw_keypad(w, part);
        break;
    default:
        break;
    }
}

int ui_more_part(const ui_widget_t *w, int x, int y)
{
    if (w->kind == UI_MONTH) {
        return month_part(w, x, y);
    }
    if (w->kind == UI_KEYPAD) {
        return keypad_part(w, x, y);
    }
    return UI_MORE_NONE;
}

void ui_more_tap(ui_widget_t *w, int part)
{
    if (part == UI_MORE_NONE) {
        return;
    }
    if (w->kind == UI_MONTH && w->data) {
        month_tap(w, part);
    } else if (w->kind == UI_KEYPAD) {
        keypad_tap(w, part);
    }
}

/* ---- Label shapes ---------------------------------------------------------------------- */

static int align_x(const ui_widget_t *w, int tw)
{
    if (w->flags & UI_F_RIGHT) {
        return w->r.x + w->r.w - tw;
    }
    if (w->flags & UI_F_CENTER) {
        return w->r.x + (w->r.w - tw) / 2;
    }
    return w->r.x;
}

/* Seven segments: a b c d e f g, bit 0 = a (top), clockwise, g the middle. */
static uint8_t seg_bits(char ch)
{
    static const uint8_t digits[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    if (ch >= '0' && ch <= '9') {
        return digits[ch - '0'];
    }
    return ch == '-' ? 0x40 : 0;
}

static void draw_digits(const ui_widget_t *w, const char *t)
{
    int H = w->r.h - 2;
    int th = H / 9 < 2 ? 2 : H / 9; /* segment thickness */
    int W = (H * 5) / 9;            /* a digit's width */
    W = W < 3 * th ? 3 * th : W;
    int gap = th + 1;
    int total = 0;
    for (const char *p = t; *p; p++) {
        total += (*p == ':' || *p == '.' ? 2 * th : W) + gap;
    }
    total -= total ? gap : 0;
    int x = align_x(w, total), y = w->r.y + 1;
    ui_color_t c = role(UI_ROLE_TEXT);
    int mid = y + (H - th) / 2;
    for (const char *p = t; *p; p++) {
        if (*p == ':') {
            ui_fb_fill_rect(x, y + H / 3 - th / 2, th, th, c);
            ui_fb_fill_rect(x, y + (2 * H) / 3 - th / 2, th, th, c);
            x += 2 * th + gap;
            continue;
        }
        if (*p == '.') {
            ui_fb_fill_rect(x, y + H - th, th, th, c);
            x += 2 * th + gap;
            continue;
        }
        uint8_t s = seg_bits(*p);
        int lh = mid - y - th + 1, lh2 = y + H - th - (mid + th) + 1; /* the upright lengths */
        if (s & 0x01) {
            ui_fb_fill_rect(x + th, y, W - 2 * th, th, c);
        }
        if (s & 0x02) {
            ui_fb_fill_rect(x + W - th, y + th, th, lh, c);
        }
        if (s & 0x04) {
            ui_fb_fill_rect(x + W - th, mid + th, th, lh2, c);
        }
        if (s & 0x08) {
            ui_fb_fill_rect(x + th, y + H - th, W - 2 * th, th, c);
        }
        if (s & 0x10) {
            ui_fb_fill_rect(x, mid + th, th, lh2, c);
        }
        if (s & 0x20) {
            ui_fb_fill_rect(x, y + th, th, lh, c);
        }
        if (s & 0x40) {
            ui_fb_fill_rect(x + th, mid, W - 2 * th, th, c);
        }
        x += W + gap;
    }
}

void ui_more_label(const ui_widget_t *w, const ui_font_t *fn)
{
    const char *t = w->text ? w->text : "";
    ui_rect_t r = w->r;
    ui_color_t bg = role(UI_ROLE_FORM_BG), fg = role(UI_ROLE_TEXT);
    int shape = w->style & UI_S_LABEL_SHAPE;
    int tw = ui_text_width(fn, t);
    if (shape == UI_S_LABEL_GROUP) {
        /* A frame, the caption breaking its top line; the inside is left alone (the
         * controls in it are drawn after). */
        int band = fn->line_height;
        ui_fb_fill_rect(r.x, r.y, r.w, band, bg);
        int ly = r.y + band / 2;
        ui_color_t fc = role(UI_ROLE_FRAME);
        ui_fb_hline(r.x, ly, r.w, fc);
        ui_fb_vline(r.x, ly, r.h - (ly - r.y), fc);
        ui_fb_vline(r.x + r.w - 1, ly, r.h - (ly - r.y), fc);
        ui_fb_hline(r.x, r.y + r.h - 1, r.w, fc);
        if (*t) {
            int max = r.w - 16;
            tw = tw > max ? max : tw;
            int x = (w->flags & (UI_F_RIGHT | UI_F_CENTER)) ? align_x(w, tw) : r.x + 8;
            x = (w->flags & UI_F_RIGHT) ? x - 8 : x;
            ui_fb_fill_rect(x - 3, r.y, tw + 6, band, bg);
            ui_text_draw_trunc(fn, x, ui_text_center_y(fn, r.y, band), t, max, fg);
        }
        return;
    }
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    if (shape == UI_S_LABEL_DIGITS) {
        draw_digits(w, t);
        return;
    }
    if (shape == UI_S_LABEL_BADGE) {
        if (!*t) { /* a dot */
            int d = (r.w < r.h ? r.w : r.h);
            d = d > 10 ? 10 : d;
            int x = align_x(w, d);
            ui_fill_circle(x + d / 2, r.y + r.h / 2, d / 2, role(UI_ROLE_TITLE_BG));
            return;
        }
        int bw = tw + (r.h > 12 ? r.h / 2 + 4 : 8);
        bw = bw > r.w ? r.w : bw;
        ui_rect_t b = ui_rect(align_x(w, bw), r.y, bw, r.h);
        ui_fill_round_rect(b, r.h / 2 > 4 ? 4 : r.h / 2, role(UI_ROLE_TITLE_BG));
        ui_draw_text_centered(fn, b, t, role(UI_ROLE_TITLE_TEXT));
        return;
    }
    /* A rule: the text in a gap. */
    bool dotted = shape == UI_S_LABEL_RULE_DOTTED;
    ui_color_t lc = role(UI_ROLE_FRAME);
    int ly = r.y + r.h / 2;
    if (!*t) {
        if (dotted) {
            ui_draw_dotted_hline(r.x, ly, r.w, lc);
        } else {
            ui_fb_hline(r.x, ly, r.w, lc);
        }
        return;
    }
    tw = tw > r.w - 16 ? r.w - 16 : tw;
    int x = (w->flags & (UI_F_RIGHT | UI_F_CENTER)) ? align_x(w, tw) : r.x + 10;
    x = (w->flags & UI_F_RIGHT) ? x - 10 : x;
    int l1 = x - 4 - r.x, x2 = x + tw + 4, l2 = r.x + r.w - x2;
    if (dotted) {
        ui_draw_dotted_hline(r.x, ly, l1 > 0 ? l1 : 0, lc);
        ui_draw_dotted_hline(x2, ly, l2 > 0 ? l2 : 0, lc);
    } else {
        ui_fb_hline(r.x, ly, l1 > 0 ? l1 : 0, lc);
        ui_fb_hline(x2, ly, l2 > 0 ? l2 : 0, lc);
    }
    ui_text_draw_trunc(fn, x, ui_text_center_y(fn, r.y, r.h), t, tw, fg);
}
