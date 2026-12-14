/*
 * form_more.c — the controls of pda.h revision 9: charts, system icons, month calendars,
 * keypads; and the label shapes (badge, rule, group box, seven-segment digits).
 */
#include "ui/form_more.h"

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "os/dt.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/theme.h"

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
    g.first = dt_week_col(dt_weekday(m->year, m->month, 1));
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
        char s[2] = {names[dt_col_wday(c)], 0};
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

/* ---- Week strip (UI_S_MONTH_WEEK, revision 26) ----------------------------------------- */

/* Always from Sunday: apps mark its days by their place (pda.h).
 * The week of the chosen day: its Sunday as a day number (dt_days_from_civil). */
static int32_t week_sunday(const ui_month_t *m)
{
    int32_t d = dt_days_from_civil(m->year, m->month, m->day);
    return d - dt_weekday(m->year, m->month, m->day);
}

static ui_rect_t week_cell(const ui_widget_t *w, int i)
{
    int head = ui_font_bold.line_height + 3, cw = w->r.w / 7;
    int x0 = w->r.x + (w->r.w - 7 * cw) / 2;
    return ui_rect(x0 + i * cw, w->r.y + head, cw, w->r.h - head);
}

static void draw_week_day(const ui_widget_t *w, int i, bool pressed)
{
    const ui_month_t *m = w->data;
    int y, mo, d;
    dt_civil_from_days(week_sunday(m) + i, &y, &mo, &d);
    ui_rect_t r = week_cell(w, i);
    bool inv = (d == m->day && mo == m->month) != pressed;
    ui_fb_fill_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2,
                    role(inv ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
    ui_color_t fg = role(inv ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (dt_day_of(tz_now()) == week_sunday(m) + i) { /* today: framed */
        ui_fb_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2,
                   role(inv ? UI_ROLE_SELECT_TEXT : UI_ROLE_FRAME));
    }
    static const char *const names = "SMTWTFS";
    char s[4] = {names[i], 0};
    int sh = ui_font_small.line_height;
    ui_draw_text_centered(&ui_font_small, ui_rect(r.x, r.y + 2, r.w, sh), s, fg);
    snprintf(s, sizeof(s), "%d", d & 63);
    bool marked = (m->marks >> i) & 1u;
    const ui_font_t *fn = marked ? &ui_font_bold : &ui_font_std;
    ui_rect_t nr = ui_rect(r.x, r.y + 2 + sh, r.w, r.h - 4 - sh - (marked ? 2 : 0));
    ui_draw_text_centered(fn, nr, s, fg);
    if (marked) { /* bold, with a bar under it, as in the month */
        ui_fb_fill_rect(r.x + r.w / 2 - 3, r.y + r.h - 3, 6, 1, fg);
    }
}

static void draw_week(const ui_widget_t *w, int part)
{
    const ui_month_t *m = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    if (!m || m->month < 1 || m->month > 12) {
        return;
    }
    int y0, m0, d0, y1, m1, d1;
    dt_civil_from_days(week_sunday(m), &y0, &m0, &d0);
    dt_civil_from_days(week_sunday(m) + 6, &y1, &m1, &d1);
    /* "Dec 6 - 12, 2026", "Nov 29 - Dec 5, 2026", "Dec 28, 2026 - Jan 3, 2027"; the day first:
     * "6 - 12 Dec 2026", "29 Nov - 5 Dec 2026", "28 Dec 2026 - 3 Jan 2027" */
    char head[60], from[20], to[20];
    if (y0 != y1) {
        dt_format_date_long(y0, m0, d0, from, sizeof(from));
        dt_format_date_long(y1, m1, d1, to, sizeof(to));
        snprintf(head, sizeof(head), "%s - %s", from, to);
    } else if (dt_order() != DT_MDY) {
        if (m0 == m1) {
            snprintf(from, sizeof(from), "%d", d0);
        } else {
            dt_format_month_day(m0, d0, from, sizeof(from));
        }
        dt_format_date_long(y1, m1, d1, to, sizeof(to));
        snprintf(head, sizeof(head), "%s - %s", from, to);
    } else {
        dt_format_month_day(m0, d0, from, sizeof(from));
        if (m0 == m1) {
            snprintf(to, sizeof(to), "%d", d1);
        } else {
            dt_format_month_day(m1, d1, to, sizeof(to));
        }
        snprintf(head, sizeof(head), "%s - %s, %d", from, to, y1);
    }
    ui_draw_text_centered(&ui_font_bold,
                          ui_rect(w->r.x + 22, w->r.y, w->r.w - 44, ui_font_bold.line_height + 1),
                          head, role(UI_ROLE_TEXT));
    draw_month_arrow(w, false, part == UI_MORE_PREV);
    draw_month_arrow(w, true, part == UI_MORE_NEXT);
    for (int i = 0; i < 7; i++) {
        draw_week_day(w, i, i + 1 == part);
    }
}

/* A day's place in the week + 1 (1..7), or an arrow. */
static int week_part(const ui_widget_t *w, int x, int y)
{
    ui_rect_t a = arrow_rect(w, false), b = arrow_rect(w, true);
    if (ui_rect_contains(&a, x, y)) {
        return UI_MORE_PREV;
    }
    if (ui_rect_contains(&b, x, y)) {
        return UI_MORE_NEXT;
    }
    for (int i = 0; i < 7; i++) {
        ui_rect_t r = week_cell(w, i);
        if (ui_rect_contains(&r, x, y)) {
            return i + 1;
        }
    }
    return UI_MORE_NONE;
}

static void week_tap(ui_widget_t *w, int part)
{
    ui_month_t *m = w->data;
    int32_t day = part > 0 ? week_sunday(m) + part - 1
                           : dt_days_from_civil(m->year, m->month, m->day) +
                                 (part == UI_MORE_NEXT ? 7 : -7);
    int y, mo, d;
    dt_civil_from_days(day, &y, &mo, &d);
    if (y < 1970 || y > 2099) {
        return;
    }
    m->year = (int16_t)y;
    m->month = (int8_t)mo;
    m->day = (int8_t)d;
    if (part > 0) {
        evt_post_ctl(EVT_CTL_SELECT, w->id, d); /* a day: the day of its month */
        return;
    }
    m->marks = 0; /* another week: the app marks its days */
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
    {3, 4, "789456123-0\b"}, /* UI_S_KEYPAD_SIGNED: the number dialog's */
};

static const keypad_layout_t *layout_of(const ui_widget_t *w)
{
    return &k_layouts[w->style < 4 ? w->style : 0];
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
        if (w->style & UI_S_MONTH_WEEK) {
            draw_week(w, part);
        } else {
            draw_month(w, part);
        }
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
        return !w->data ? UI_MORE_NONE
               : (w->style & UI_S_MONTH_WEEK) ? week_part(w, x, y)
                                              : month_part(w, x, y);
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
    if (w->kind == UI_MONTH && w->data && (w->style & UI_S_MONTH_WEEK)) {
        week_tap(w, part);
    } else if (w->kind == UI_MONTH && w->data) {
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

int ui_sysicon_find(const char *name, int n)
{
    if (!name) {
        return -1;
    }
    size_t len = n < 0 ? strlen(name) : (size_t)n;
    for (int i = 0; i < ui_sysicon_count; i++) {
        if (strlen(ui_sysicon_names[i]) == len && !memcmp(ui_sysicon_names[i], name, len)) {
            return i;
        }
    }
    return -1;
}

/* ==== pda.h revision 10 (Tier 3) ======================================================== */

/* ---- Gauge and page dots --------------------------------------------------------------- */

static void draw_gauge(const ui_widget_t *w, const ui_range_t *g)
{
    const ui_font_t *fn = &ui_font_small;
    ui_rect_t r = w->r;
    const ui_font_t *bf = &ui_font_bold;
    int cx = r.x + r.w / 2, cy = r.y + r.h - bf->line_height - 5; /* the readout under it */
    int rad = r.w / 2 - 2;
    rad = rad > cy - r.y - 2 ? cy - r.y - 2 : rad;
    if (rad < 6) {
        return;
    }
    ui_color_t fc = role(UI_ROLE_FRAME), tc = role(UI_ROLE_TEXT);
    /* The arc, two pixels thick, and a tick at every tenth (longer at the ends and middle). */
    int steps = rad * 4;
    for (int i = 0; i <= steps; i++) {
        float a = 3.14159265f * (float)i / (float)steps;
        float c = cosf(a), sn = sinf(a);
        for (int k = 0; k < 2; k++) {
            ui_fb_set_pixel(cx - (int)lroundf(c * (float)(rad - k)),
                            cy - (int)lroundf(sn * (float)(rad - k)), fc);
        }
    }
    for (int t = 0; t <= 10; t++) {
        float a = 3.14159265f * (float)t / 10.0f;
        float c = cosf(a), sn = sinf(a);
        int len = (t % 5 == 0) ? rad / 4 + 2 : rad / 6 + 1;
        ui_fb_line(cx - (int)lroundf(c * (float)(rad - 2)),
                   cy - (int)lroundf(sn * (float)(rad - 2)),
                   cx - (int)lroundf(c * (float)(rad - 2 - len)),
                   cy - (int)lroundf(sn * (float)(rad - 2 - len)), fc);
    }
    int range = g->max - g->min;
    float f = range > 0 ? (float)(g->value - g->min) / (float)range : 0.0f;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    float a = 3.14159265f * f;
    int nx = cx - (int)lroundf(cosf(a) * (float)(rad - 5));
    int ny = cy - (int)lroundf(sinf(a) * (float)(rad - 5));
    ui_color_t ink = role(UI_ROLE_ACCENT);
    ui_fb_line(cx, cy, nx, ny, ink);
    ui_fb_line(cx + 1, cy, nx + 1, ny, ink);
    ui_fb_line(cx, cy - 1, nx, ny - 1, ink);
    ui_fill_circle(cx, cy, 3, tc);
    char lo[12], hi[12], v[12];
    snprintf(lo, sizeof(lo), "%d", g->min);
    snprintf(hi, sizeof(hi), "%d", g->max);
    snprintf(v, sizeof(v), "%d", g->value);
    int ly = cy + 7;
    ui_text_draw(fn, cx - rad, ly, lo, tc);
    ui_text_draw(fn, cx + rad - ui_text_width(fn, hi), ly, hi, tc);
    ui_text_draw(bf, cx - ui_text_width(bf, v) / 2, cy + 5, v, tc);
}

static void draw_page_dots(const ui_widget_t *w, const ui_range_t *g)
{
    int n = g->max - g->min + 1;
    n = n < 1 ? 1 : n > 24 ? 24 : n;
    int d = w->r.h < 8 ? w->r.h : 8;
    d = d < 3 ? 3 : d;
    int pitch = d + 5;
    while (pitch > d + 1 && n * pitch - (pitch - d) > w->r.w) {
        pitch--;
    }
    int x = w->r.x + (w->r.w - (n * pitch - (pitch - d))) / 2, cy = w->r.y + w->r.h / 2;
    for (int i = 0; i < n; i++, x += pitch) {
        if (i == g->value - g->min) {
            ui_fill_circle(x + d / 2, cy, d / 2, role(UI_ROLE_TEXT));
        } else {
            ui_draw_circle(x + d / 2, cy, d / 2, role(UI_ROLE_FRAME));
        }
    }
}

/* A vertical meter: a frame filling from the bottom, a tick at each quarter beside it. */
static void draw_meter(const ui_widget_t *w, const ui_range_t *g)
{
    ui_color_t fc = role(UI_ROLE_FRAME);
    int bw = w->r.w > 8 ? w->r.w - 5 : w->r.w; /* the bar; the ticks to its right */
    ui_rect_t b = ui_rect(w->r.x, w->r.y, bw, w->r.h);
    ui_fb_rect(b.x, b.y, b.w, b.h, fc);
    int range = g->max - g->min, in = b.h - 4;
    int fill = range > 0 ? (int)((long)(g->value - g->min) * in / range) : 0;
    fill = fill < 0 ? 0 : fill > in ? in : fill;
    ui_fb_fill_rect(b.x + 2, b.y + 2 + in - fill, b.w - 4, fill, role(UI_ROLE_ACCENT));
    for (int q = 0; q <= 4 && bw < w->r.w; q++) {
        int y = b.y + 2 + in - (in * q) / 4 - (q == 4 ? 0 : 1);
        ui_fb_hline(b.x + b.w + 1, y < b.y ? b.y : y, q % 2 ? 2 : 4, fc);
    }
}

/* A busy bar: diagonal stripes, one step further along for each value (no timer: the app
 * moves it as it works). */
static void draw_busy(const ui_widget_t *w, const ui_range_t *g)
{
    ui_rect_t r = w->r;
    ui_color_t on = role(UI_ROLE_ACCENT), off = role(UI_ROLE_FORM_BG);
    int shift = ((g->value % 8) + 8) % 8;
    for (int y = 2; y < r.h - 2; y++) {
        for (int x = 2; x < r.w - 2; x++) {
            ui_fb_set_pixel(r.x + x, r.y + y, ((x + y - shift * 2 + 64) / 8) % 2 ? on : off);
        }
    }
    ui_draw_round_rect(r, 3, role(UI_ROLE_FRAME));
}

void ui_more_progress(const ui_widget_t *w)
{
    const ui_range_t *g = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    if (!g) {
        return;
    }
    if (w->style == UI_S_PROGRESS_GAUGE) {
        draw_gauge(w, g);
    } else if (w->style == UI_S_PROGRESS_METER) {
        draw_meter(w, g);
    } else if (w->style == UI_S_PROGRESS_BUSY) {
        draw_busy(w, g);
    } else {
        draw_page_dots(w, g);
    }
}

/* ---- Star rating ----------------------------------------------------------------------- */

static void star_geo(const ui_widget_t *w, int *n, int *s, int *pitch, int *x0)
{
    const ui_range_t *g = w->data;
    *n = g->max - g->min;
    *n = *n < 1 ? 1 : *n > 10 ? 10 : *n;
    int size = w->r.h;
    if (size * *n + 2 * (*n - 1) > w->r.w) {
        size = (w->r.w - 2 * (*n - 1)) / *n;
    }
    *s = size >= 32 ? 2 : 1; /* the star icon at 1x or 2x */
    *pitch = 16 * *s + 2;
    *x0 = w->r.x;
}

void ui_more_stars(const ui_widget_t *w)
{
    const ui_range_t *g = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    if (!g) {
        return;
    }
    int n, s, pitch, x;
    star_geo(w, &n, &s, &pitch, &x);
    const uint8_t *b = ui_sysicons[(w->style & UI_S_SLIDER_HEARTS) ? 11 /* heart */ : 3 /* star */];
    int y = w->r.y + (w->r.h - 16 * s) / 2;
    ui_color_t on = role(UI_ROLE_ACCENT), off = role(UI_ROLE_FRAME);
    for (int i = 0; i < n; i++, x += pitch) {
        bool lit = g->value - g->min > i;
        if (w->style & UI_S_SLIDER_ROUND) { /* dots: filled or rings */
            int rad = 8 * s - 2 - s;
            int cx = x + 8 * s, cy = y + 8 * s;
            if (lit) {
                ui_fill_circle(cx, cy, rad, on);
            } else {
                ui_draw_circle(cx, cy, rad, off);
            }
            continue;
        }
        for (int r = 0; r < 16; r++) {
            for (int k = 0; k < 16; k++) {
#define PX(rr, kk)                                                                                 \
    ((rr) >= 0 && (rr) < 16 && (kk) >= 0 && (kk) < 16 &&                                           \
     ((b[2 * (rr) + (kk) / 8] >> (7 - (kk) % 8)) & 1))
                if (!PX(r, k)) {
                    continue;
                }
                /* an unlit star is only its outline */
                bool edge = !PX(r - 1, k) || !PX(r + 1, k) || !PX(r, k - 1) || !PX(r, k + 1);
                if (lit || edge) {
                    ui_fb_fill_rect(x + k * s, y + r * s, s, s, lit ? on : off);
                }
#undef PX
            }
        }
    }
}

int ui_more_stars_value(const ui_widget_t *w, int x)
{
    const ui_range_t *g = w->data;
    int n, s, pitch, x0;
    star_geo(w, &n, &s, &pitch, &x0);
    int i = x < x0 ? -1 : (x - x0) / pitch; /* the star under the pen, from 0 */
    if (i < 0) {
        return g->min;
    }
    return g->min + (i + 1 > n ? n : i + 1);
}

/* ---- Icon grid and outline lists --------------------------------------------------------- */

bool ui_more_list(const ui_widget_t *w)
{
    return w->kind == UI_LIST && (w->style & (UI_S_LIST_GRID | UI_S_LIST_OUTLINE));
}

#define GRID_MIN_W 52

typedef struct {
    int cols, rows, cw, ch, x0, y0;
    bool arrows;
} grid_geo_t;

static grid_geo_t grid_geo(const ui_widget_t *w)
{
    const ui_list_t *l = w->data;
    grid_geo_t g;
    g.ch = 16 + ui_font_small.line_height + 6;
    g.rows = (w->r.h - 2) / g.ch;
    g.rows = g.rows < 1 ? 1 : g.rows;
    int avail = w->r.w - 2;
    g.cols = avail / GRID_MIN_W;
    g.cols = g.cols < 1 ? 1 : g.cols;
    g.arrows = l->count > g.cols * g.rows;
    if (g.arrows) {
        avail -= 12;
        g.cols = avail / GRID_MIN_W < 1 ? 1 : avail / GRID_MIN_W;
    }
    g.cw = avail / g.cols;
    g.x0 = w->r.x + 1;
    g.y0 = w->r.y + 1;
    return g;
}

static void grid_draw(ui_widget_t *w, int hilite)
{
    ui_list_t *l = w->data;
    grid_geo_t g = grid_geo(w);
    const ui_font_t *fn = &ui_font_small;
    for (int i = 0; i < g.cols * g.rows; i++) {
        int idx = l->top + i;
        if (idx >= l->count) {
            break;
        }
        ui_rect_t c = ui_rect(g.x0 + (i % g.cols) * g.cw, g.y0 + (i / g.cols) * g.ch, g.cw, g.ch);
        bool sel = idx == hilite;
        if (sel) {
            ui_fill_round_rect(ui_rect(c.x + 1, c.y + 1, c.w - 2, c.h - 2), 3,
                               role(UI_ROLE_SELECT_BG));
        }
        ui_color_t fg = role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
        const char *s = l->items[idx], *tab = strchr(s, '\t');
        int icon = tab ? ui_sysicon_find(s, (int)(tab - s)) : -1;
        const char *label = tab ? tab + 1 : s;
        ui_draw_sysicon(icon, c.x + (c.w - 16) / 2, c.y + 3, 1, fg);
        int tw = ui_text_width(fn, label);
        int max = c.w - 4;
        ui_text_draw_trunc(fn, c.x + 2 + (tw < max ? (max - tw) / 2 : 0), c.y + 16 + 4, label, max,
                           fg);
    }
    int ax = w->r.x + w->r.w - 10;
    if (l->top > 0) {
        ui_draw_arrow_up(ax, w->r.y + 4, 7, role(UI_ROLE_FRAME));
    }
    if (l->top + g.cols * g.rows < l->count) {
        ui_draw_arrow_down(ax, g.y0 + g.rows * g.ch - 7, 7, role(UI_ROLE_FRAME));
    }
}

static int grid_row_at(const ui_widget_t *w, int x, int y)
{
    const ui_list_t *l = w->data;
    grid_geo_t g = grid_geo(w);
    if (g.arrows && x >= w->r.x + w->r.w - 12) {
        if (y < w->r.y + g.ch && l->top > 0) {
            return UI_LIST_ARROW_UP;
        }
        if (y >= g.y0 + (g.rows - 1) * g.ch && l->top + g.cols * g.rows < l->count) {
            return UI_LIST_ARROW_DOWN;
        }
        return -1;
    }
    int c = (x - g.x0) / g.cw, r = (y - g.y0) / g.ch;
    if (x < g.x0 || y < g.y0 || c >= g.cols || r >= g.rows) {
        return -1;
    }
    int idx = l->top + r * g.cols + c;
    return idx < l->count ? idx : -1;
}

/* Outline: a level is two leading spaces. */
static int depth_of(const char *s)
{
    int n = 0;
    while (s[n] == ' ') {
        n++;
    }
    return n / 2;
}

static bool folded(const ui_list_t *l, int i)
{
    return l->checks && ((l->checks[i >> 3] >> (i & 7)) & 1);
}

static bool is_parent(const ui_list_t *l, int i)
{
    return i + 1 < l->count && depth_of(l->items[i + 1]) > depth_of(l->items[i]);
}

/* The next item shown after item i (i = -1: the first), or l->count. */
static int next_shown(const ui_list_t *l, int i)
{
    if (i < 0) {
        return l->count > 0 ? 0 : l->count;
    }
    int d = depth_of(l->items[i]);
    int j = i + 1;
    if (folded(l, i)) {
        while (j < l->count && depth_of(l->items[j]) > d) {
            j++;
        }
    }
    return j;
}

/* Items shown, in all (rows). */
static int shown_count(const ui_list_t *l)
{
    int n = 0;
    for (int i = next_shown(l, -1); i < l->count; i = next_shown(l, i)) {
        n++;
    }
    return n;
}

/* The item on shown row v, or -1. */
static int shown_item(const ui_list_t *l, int v)
{
    for (int i = next_shown(l, -1); i < l->count; i = next_shown(l, i)) {
        if (v-- == 0) {
            return i;
        }
    }
    return -1;
}

#define OUTLINE_INDENT 10

/* Tree view (outline + icons): rows tall enough for an icon. */
static int outline_lh(const ui_widget_t *w)
{
    const ui_font_t *fn = w->font ? w->font : &ui_font_std;
    return (w->style & UI_S_LIST_ICONS) && fn->line_height < 18 ? 18 : fn->line_height;
}

/* Does a later item at depth d + 1 hang from the same level-d branch as item i (a guide
 * line goes on down)? */
static bool branch_goes_on(const ui_list_t *l, int i, int d)
{
    for (int j = i + 1; j < l->count; j++) {
        int dj = depth_of(l->items[j]);
        if (dj <= d) {
            return false;
        }
        if (dj == d + 1) {
            return true;
        }
    }
    return false;
}

/* A tree's dotted guides for row `item`: a line down for each open branch to its left,
 * an elbow into the item itself. */
static void tree_guides(const ui_list_t *l, int item, ui_rect_t row)
{
    ui_color_t c = role(UI_ROLE_FRAME);
    int d = depth_of(l->items[item]), mid = row.y + row.h / 2;
    for (int k = 0; k < d; k++) {
        int gx = row.x + 3 + k * OUTLINE_INDENT + 3;
        bool on = branch_goes_on(l, item, k);
        if (k == d - 1) { /* the item's own branch: down to it, on if a sibling follows */
            ui_draw_dotted_vline(gx, row.y, (on ? row.h : row.h / 2 + 1), c);
            /* across to the arrow, or on to the icon of an item without children */
            ui_draw_dotted_hline(gx, mid, OUTLINE_INDENT - 1 + (is_parent(l, item) ? 0 : 8), c);
        } else if (on) {
            ui_draw_dotted_vline(gx, row.y, row.h, c);
        }
    }
}

static void outline_draw(ui_widget_t *w, int hilite)
{
    ui_list_t *l = w->data;
    const ui_font_t *fn = w->font ? w->font : &ui_font_std;
    bool tree = (w->style & UI_S_LIST_ICONS) != 0;
    int lh = outline_lh(w), vis = (w->r.h - 2) / lh, total = shown_count(l);
    vis = vis < 1 ? 1 : vis;
    bool more_up = l->top > 0, more_down = l->top + vis < total;
    int text_w = w->r.w - 2 - ((more_up || more_down) ? 12 : 2);
    int item = shown_item(l, l->top);
    for (int r = 0; r < vis && item >= 0 && item < l->count; r++, item = next_shown(l, item)) {
        ui_rect_t row = ui_rect(w->r.x + 1, w->r.y + 1 + r * lh, w->r.w - 2, lh);
        bool sel = item == hilite;
        const char *s = l->items[item];
        int d = depth_of(s);
        int x = row.x + 3 + d * OUTLINE_INDENT;
        if (sel) {
            ui_fb_fill_rect(x + OUTLINE_INDENT - 2, row.y,
                            row.x + text_w - (x + OUTLINE_INDENT - 2), row.h,
                            role(UI_ROLE_SELECT_BG));
        }
        if (tree) {
            tree_guides(l, item, row);
        }
        if (is_parent(l, item)) {
            ui_color_t ac = role(UI_ROLE_TEXT);
            if (folded(l, item)) {
                ui_draw_arrow_right(x + 1, row.y + (lh - 7) / 2, 7, ac);
            } else {
                ui_draw_arrow_down(x, row.y + (lh - 4) / 2, 7, ac);
            }
        }
        while (*s == ' ') {
            s++;
        }
        ui_color_t fg = role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_MENU_TEXT);
        int tx = x + OUTLINE_INDENT;
        if (tree) { /* "icon\tText": the icon, then the text */
            const char *tab = strchr(s, '\t');
            int icon = tab ? ui_sysicon_find(s, (int)(tab - s)) : -1;
            if (icon >= 0) {
                ui_draw_sysicon(icon, tx, row.y + (row.h - 16) / 2, 1, fg);
            }
            s = tab ? tab + 1 : s;
            tx += 19;
        }
        ui_text_draw_trunc(fn, tx, ui_text_center_y(fn, row.y, row.h), s, row.x + text_w - tx, fg);
    }
    int ax = w->r.x + w->r.w - 10;
    if (more_up) {
        ui_draw_arrow_up(ax, w->r.y + 4, 7, role(UI_ROLE_FRAME));
    }
    if (more_down) {
        ui_draw_arrow_down(ax, w->r.y + 1 + vis * lh - 7, 7, role(UI_ROLE_FRAME));
    }
}

static int outline_row_at(const ui_widget_t *w, int x, int y)
{
    const ui_list_t *l = w->data;
    int lh = outline_lh(w), vis = (w->r.h - 2) / lh, total = shown_count(l);
    vis = vis < 1 ? 1 : vis;
    int r = (y - w->r.y - 1) / lh;
    if (y < w->r.y + 1 || r >= vis) {
        return -1;
    }
    if (x >= w->r.x + w->r.w - 12) {
        if (r == 0 && l->top > 0) {
            return UI_LIST_ARROW_UP;
        }
        if (r == vis - 1 && l->top + vis < total) {
            return UI_LIST_ARROW_DOWN;
        }
    }
    int item = shown_item(l, l->top + r);
    if (item < 0) {
        return -1;
    }
    int ax = w->r.x + 1 + 3 + depth_of(l->items[item]) * OUTLINE_INDENT;
    if (is_parent(l, item) && x < ax + OUTLINE_INDENT + 2) {
        return UI_MORE_FOLD(item);
    }
    return item;
}

void ui_more_list_draw(ui_widget_t *w, int hilite)
{
    ui_fb_fill_rect(w->r.x + 1, w->r.y + 1, w->r.w - 2, w->r.h - 2, role(UI_ROLE_MENU_BG));
    if (w->style & UI_S_LIST_GRID) {
        grid_draw(w, hilite);
    } else {
        outline_draw(w, hilite);
    }
}

int ui_more_list_row_at(const ui_widget_t *w, int x, int y)
{
    return (w->style & UI_S_LIST_GRID) ? grid_row_at(w, x, y) : outline_row_at(w, x, y);
}

void ui_more_list_scroll(ui_widget_t *w, int dir)
{
    ui_list_t *l = w->data;
    int step, total, vis;
    if (w->style & UI_S_LIST_GRID) {
        grid_geo_t g = grid_geo(w);
        vis = g.cols * g.rows;
        step = g.cols * (g.rows > 1 ? g.rows - 1 : 1);
        total = (l->count + g.cols - 1) / g.cols * g.cols;
    } else {
        vis = (w->r.h - 2) / outline_lh(w);
        vis = vis < 1 ? 1 : vis;
        step = vis > 1 ? vis - 1 : 1;
        total = shown_count(l);
    }
    l->top = (int16_t)clampi(l->top + dir * step, 0, total > vis ? total - vis : 0);
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FRAME));
    ui_more_list_draw(w, l->sel);
}

void ui_more_fold(ui_widget_t *w, int item)
{
    ui_list_t *l = w->data;
    if (!l->checks || item < 0 || item >= l->count) {
        return;
    }
    l->checks[item >> 3] ^= (uint8_t)(1u << (item & 7));
    int total = shown_count(l);
    int vis = (w->r.h - 2) / outline_lh(w);
    if (l->top > 0 && l->top + vis > total) {
        l->top = (int16_t)(total > vis ? total - vis : 0);
    }
}

/* ---- Toolbar and swatches ---------------------------------------------------------------- */

static int tabs_cells(const ui_widget_t *w, int *cw)
{
    const ui_list_t *l = w->data;
    int n = w->style == UI_S_TABS_SWATCH ? 8 : (l ? l->count : 0);
    if (n <= 0) {
        *cw = 0;
        return 0;
    }
    *cw = w->r.w / n;
    if (w->style == UI_S_TABS_TOOLBAR && *cw > w->r.h + 6) {
        *cw = w->r.h + 6; /* square-ish buttons, from the left */
    }
    return n;
}

bool ui_more_pattern(int i, int x, int y)
{
    switch (i) {
    case 0:
        return true;
    case 1: /* three in four */
        return !((x & 1) && (y & 1));
    case 2: /* checks */
        return ((x ^ y) & 1) == 0;
    case 3: /* one in four */
        return (x & 1) == 0 && (y & 1) == 0;
    case 4: /* rows */
        return (y % 3) == 0;
    case 5: /* columns */
        return (x % 3) == 0;
    case 6: /* diagonals */
        return ((x + y) % 4) == 0;
    default:
        return false;
    }
}

void ui_more_tabs(const ui_widget_t *w, int pressed)
{
    const ui_list_t *l = w->data;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    int cw, n = tabs_cells(w, &cw);
    ui_color_t fc = role(UI_ROLE_FRAME);
    for (int i = 0; i < n; i++) {
        ui_rect_t c = ui_rect(w->r.x + i * cw, w->r.y, cw - 2, w->r.h);
        if (w->style == UI_S_TABS_TOOLBAR) {
            bool down = i == pressed;
            if (down) {
                ui_fill_round_rect(c, 3, role(UI_ROLE_SELECT_BG));
            } else {
                ui_draw_round_rect(c, 3, fc);
            }
            const char *s = l->items[i], *tab = strchr(s, '\t');
            int icon = ui_sysicon_find(s, tab ? (int)(tab - s) : -1);
            ui_color_t fg = role(down ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
            if (icon >= 0) {
                ui_draw_sysicon(icon, c.x + (c.w - 16) / 2, c.y + (c.h - 16) / 2, 1, fg);
            } else {
                ui_draw_text_centered(&ui_font_small, c, s, fg);
            }
            continue;
        }
        /* A swatch: the colour, or in mono a pattern; the chosen one framed twice. */
        bool sel = l && i == l->sel;
        ui_rect_t in = ui_rect(c.x + 3, c.y + 3, c.w - 6, c.h - 6);
        if (ui_theme_is_color()) {
            ui_fb_fill_rect(in.x, in.y, in.w, in.h, (ui_color_t)i);
        } else {
            for (int y = 0; y < in.h; y++) {
                for (int x = 0; x < in.w; x++) {
                    ui_fb_set_pixel(in.x + x, in.y + y,
                                    ui_more_pattern(i, x, y) ? role(UI_ROLE_TEXT)
                                                             : role(UI_ROLE_FORM_BG));
                }
            }
        }
        ui_fb_rect(in.x - 1, in.y - 1, in.w + 2, in.h + 2, fc);
        if (sel || i == pressed) {
            ui_fb_rect(c.x, c.y, c.w, c.h, role(UI_ROLE_TEXT));
            ui_fb_rect(c.x + 1, c.y + 1, c.w - 2, c.h - 2, role(UI_ROLE_TEXT));
        }
    }
}

int ui_more_tab_at(const ui_widget_t *w, int x)
{
    int cw, n = tabs_cells(w, &cw);
    if (cw <= 0 || x < w->r.x) {
        return -1;
    }
    int i = (x - w->r.x) / cw;
    return i < n ? i : -1;
}

/* ---- Hold to confirm --------------------------------------------------------------------- */

void ui_more_hold(const ui_widget_t *w, int ticks)
{
    ui_rect_t r = w->r;
    ui_color_t fc = role(UI_ROLE_FRAME);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, role(UI_ROLE_FORM_BG));
    ui_draw_round_rect(r, 4, fc);
    const ui_font_t *fn = w->font ? w->font : &ui_font_std;
    const char *t = w->text ? w->text : "";
    ui_rect_t in = ui_rect(r.x + 2, r.y, r.w - 4, r.h);
    ui_draw_text_centered(fn, in, t, role(UI_ROLE_TEXT));
    /* The part held so far, from the left, in the selection colours. */
    ticks = ticks < 0 ? 0 : ticks > UI_MORE_HOLD_TICKS ? UI_MORE_HOLD_TICKS : ticks;
    int fw = (r.w - 2) * ticks / UI_MORE_HOLD_TICKS;
    if (fw > 0) {
        ui_rect_t old = ui_fb_get_clip();
        ui_rect_t clip = ui_rect_intersect(old, ui_rect(r.x + 1, r.y + 1, fw, r.h - 2));
        ui_fb_set_clip(&clip);
        ui_fill_round_rect(ui_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2), 3, role(UI_ROLE_SELECT_BG));
        ui_draw_text_centered(fn, in, t, role(UI_ROLE_SELECT_TEXT));
        ui_fb_set_clip(&old);
    }
    /* A dotted line along the bottom: this one is held, not tapped. */
    ui_draw_dotted_hline(r.x + 5, r.y + r.h - 3, r.w - 10, fc);
}

/* ---- Combo field ------------------------------------------------------------------------- */

void ui_more_combo_frame(const ui_widget_t *w)
{
    ui_color_t fc = role(UI_ROLE_FRAME);
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, fc);
    int ax = w->r.x + w->r.w - UI_MORE_COMBO_W;
    ui_fb_vline(ax, w->r.y, w->r.h, fc);
    ui_draw_arrow_down(ax + (UI_MORE_COMBO_W - 7) / 2 + 1, w->r.y + (w->r.h - 4) / 2, 7,
                       role(UI_ROLE_TEXT));
}

/* ---- Ink pad ----------------------------------------------------------------------------- */

static int s_ink_x, s_ink_y; /* the stroke's last point (one pen at a time) */

static ui_rect_t ink_area(const ui_widget_t *w)
{
    return ui_rect(w->r.x + 1, w->r.y + 1, w->r.w - 2, w->r.h - 2);
}

void ui_more_sketch_draw(const ui_widget_t *w)
{
    const ui_bitmap_t *b = w->data;
    ui_rect_t a = ink_area(w);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FORM_BG));
    ui_fb_rect(w->r.x, w->r.y, w->r.w, w->r.h, role(UI_ROLE_FRAME));
    if (w->style == UI_S_SKETCH_SIGN && a.h > 20) {
        int ly = a.y + a.h - 12;
        ui_draw_dotted_hline(a.x + 6, ly, a.w - 12, role(UI_ROLE_FRAME));
        int cx = a.x + 9, cy = ly - 6;
        ui_fb_line(cx - 3, cy - 3, cx + 3, cy + 3, role(UI_ROLE_FRAME));
        ui_fb_line(cx - 3, cy + 3, cx + 3, cy - 3, role(UI_ROLE_FRAME));
    }
    if (b && b->bits) {
        ui_fb_bitmap(a.x, a.y, b->bits, b->w < a.w ? b->w : a.w, b->h < a.h ? b->h : a.h, b->stride,
                     role(UI_ROLE_INK));
    }
}

static void ink_dot(ui_widget_t *w, int x, int y)
{
    ui_bitmap_t *b = w->data;
    ui_rect_t a = ink_area(w);
    for (int dy = 0; dy < 2; dy++) {
        for (int dx = 0; dx < 2; dx++) {
            int px = x + dx - a.x, py = y + dy - a.y;
            if (px < 0 || py < 0 || px >= b->w || py >= b->h || px >= a.w || py >= a.h) {
                continue;
            }
            uint8_t *bits = (uint8_t *)b->bits; /* the ink pad's own buffer */
            bits[py * b->stride + px / 8] |= (uint8_t)(0x80u >> (px % 8));
            ui_fb_set_pixel(x + dx, y + dy, role(UI_ROLE_INK));
        }
    }
}

void ui_more_sketch_pen(ui_widget_t *w, int x, int y, bool down)
{
    ui_bitmap_t *b = w->data;
    if (!b || !b->bits) {
        return;
    }
    if (down) {
        s_ink_x = x;
        s_ink_y = y;
        ink_dot(w, x, y);
        return;
    }
    /* A line from the last point (Bresenham), two pixels wide. */
    int x0 = s_ink_x, y0 = s_ink_y, dx = abs(x - x0), dy = -abs(y - y0);
    int sx = x0 < x ? 1 : -1, sy = y0 < y ? 1 : -1, err = dx + dy;
    for (;;) {
        ink_dot(w, x0, y0);
        if (x0 == x && y0 == y) {
            break;
        }
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
    s_ink_x = x;
    s_ink_y = y;
}
