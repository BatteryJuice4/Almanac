#include "os/tr.h"
#include "os/dt.h"
#include "ui/utf8.h"
#include "ui/draw.h"

#include <string.h>
#include <stddef.h>

/* Fill inset of the first rows of a rounded corner, per radius. */
static const uint8_t s_inset1[] = {1};
static const uint8_t s_inset2[] = {2, 1};
static const uint8_t s_inset3[] = {3, 1, 1};
static const uint8_t s_inset4[] = {4, 2, 1, 1};
static const uint8_t *const s_insets[] = {NULL, s_inset1, s_inset2, s_inset3, s_inset4};

static int clamp_radius(ui_rect_t r, int radius)
{
    if (radius < 0) {
        radius = 0;
    }
    if (radius > 4) {
        radius = 4;
    }
    while (radius > 0 && (2 * radius > r.w || 2 * radius > r.h)) {
        radius--;
    }
    return radius;
}

void ui_fill_round_rect(ui_rect_t r, int radius, ui_color_t c)
{
    radius = clamp_radius(r, radius);
    const uint8_t *in = s_insets[radius];
    for (int i = 0; i < radius; i++) {
        ui_fb_hline(r.x + in[i], r.y + i, r.w - 2 * in[i], c);
        ui_fb_hline(r.x + in[i], r.y + r.h - 1 - i, r.w - 2 * in[i], c);
    }
    ui_fb_fill_rect(r.x, r.y + radius, r.w, r.h - 2 * radius, c);
}

void ui_draw_round_rect(ui_rect_t r, int radius, ui_color_t c)
{
    if (r.w <= 0 || r.h <= 0) {
        return;
    }
    radius = clamp_radius(r, radius);
    if (radius == 0) {
        ui_fb_rect(r.x, r.y, r.w, r.h, c);
        return;
    }
    const uint8_t *in = s_insets[radius];
    int x1 = r.x + r.w - 1, y1 = r.y + r.h - 1;
    ui_fb_hline(r.x + radius, r.y, r.w - 2 * radius, c);
    ui_fb_hline(r.x + radius, y1, r.w - 2 * radius, c);
    ui_fb_vline(r.x, r.y + radius, r.h - 2 * radius, c);
    ui_fb_vline(x1, r.y + radius, r.h - 2 * radius, c);
    for (int i = 1; i < radius; i++) {
        /* Pixels from this row's inset up to just before the previous row's inset. */
        int a = in[i], b = in[i - 1] - 1;
        if (b < a) {
            b = a;
        }
        for (int x = a; x <= b; x++) {
            ui_fb_set_pixel(r.x + x, r.y + i, c);
            ui_fb_set_pixel(x1 - x, r.y + i, c);
            ui_fb_set_pixel(r.x + x, y1 - i, c);
            ui_fb_set_pixel(x1 - x, y1 - i, c);
        }
    }
}

void ui_draw_arrow_down(int x, int y, int w, ui_color_t c)
{
    for (int i = 0; i < (w + 1) / 2; i++) {
        ui_fb_hline(x + i, y + i, w - 2 * i, c);
    }
}

void ui_draw_arrow_up(int x, int y, int w, ui_color_t c)
{
    int rows = (w + 1) / 2;
    for (int i = 0; i < rows; i++) {
        ui_fb_hline(x + i, y + rows - 1 - i, w - 2 * i, c);
    }
}

void ui_draw_arrow_right(int x, int y, int w, ui_color_t c)
{
    for (int i = 0; i < (w + 1) / 2; i++) {
        ui_fb_vline(x + i, y + i, w - 2 * i, c);
    }
}

void ui_draw_arrow_left(int x, int y, int w, ui_color_t c)
{
    int cols = (w + 1) / 2;
    for (int i = 0; i < cols; i++) {
        ui_fb_vline(x + cols - 1 - i, y + i, w - 2 * i, c);
    }
}

void ui_draw_check(int x, int y, ui_color_t c)
{
    static const uint8_t bits[7] = {0x01, 0x03, 0x86, 0xCC, 0x78, 0x30, 0x00};
    /* Two-pixel stroke: bits above, drawn twice offset by one row. */
    ui_fb_bitmap(x, y, bits, 8, 7, 1, c);
    ui_fb_bitmap(x, y + 1, bits, 8, 6, 1, c);
}

void ui_draw_dotted_hline(int x, int y, int w, ui_color_t c)
{
    for (int xx = x + ((x + y) & 1); xx < x + w; xx += 2) {
        ui_fb_set_pixel(xx, y, c);
    }
}

void ui_draw_dotted_vline(int x, int y, int h, ui_color_t c)
{
    for (int yy = y + ((x + y) & 1); yy < y + h; yy += 2) {
        ui_fb_set_pixel(x, yy, c);
    }
}

void ui_fill_circle(int cx, int cy, int r, ui_color_t c)
{
    /* Row half-widths from x^2 + y^2 <= r^2 + r (rounder than <= r^2 at small sizes). */
    for (int dy = -r; dy <= r; dy++) {
        int dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= r * r + r) {
            dx++;
        }
        ui_fb_hline(cx - dx, cy + dy, 2 * dx + 1, c);
    }
}

/* Half-width of ui_fill_circle()'s row dy for radius r, or -1 if the row is outside it. */
static int circle_dx(int r, int dy)
{
    if (dy < -r || dy > r) {
        return -1;
    }
    int dx = 0;
    while ((dx + 1) * (dx + 1) + dy * dy <= r * r + r) {
        dx++;
    }
    return dx;
}

void ui_draw_circle(int cx, int cy, int r, ui_color_t c)
{
    /* The disc of radius r without the disc of radius r - 1. */
    for (int dy = -r; dy <= r; dy++) {
        int out = circle_dx(r, dy), in = circle_dx(r - 1, dy);
        if (in < 0) {
            ui_fb_hline(cx - out, cy + dy, 2 * out + 1, c);
        } else {
            ui_fb_hline(cx - out, cy + dy, out - in, c);
            ui_fb_hline(cx + in + 1, cy + dy, out - in, c);
        }
    }
}

void ui_draw_shadow(ui_rect_t r, ui_color_t c)
{
    ui_fb_vline(r.x + r.w, r.y + 2, r.h - 1, c);
    ui_fb_hline(r.x + 2, r.y + r.h, r.w - 1, c);
}

const char *ui_wday_letter(int wday)
{
    static char s[8];
    const char *name = tr(dt_wday_short[wday]);
    int n;
    utf8_decode(name, -1, &n);
    n = n < (int)sizeof(s) ? n : 0;
    memcpy(s, name, (size_t)n);
    s[n] = '\0';
    if (s[0] >= 'a' && s[0] <= 'z') {
        s[0] = (char)(s[0] - 'a' + 'A');
    }
    return s;
}

void ui_draw_text_centered(const ui_font_t *f, ui_rect_t r, const char *s, ui_color_t c)
{
    s = tr_fixed(s);
    f = ui_font_fit(f, s, r.w);
    int w = ui_text_width(f, s);
    int x = r.x + (r.w - w) / 2;
    if (w > r.w) {
        ui_text_draw_trunc(f, r.x, ui_text_center_y(f, r.y, r.h), s, r.w, c);
        return;
    }
    ui_text_draw(f, x, ui_text_center_y(f, r.y, r.h), s, c);
}

typedef struct {
    const ui_font_t *f;
    ui_rect_t r;
    ui_color_t c;
    bool center;
    int y, n;
} para_t;

static void para_line(void *ctx, const char *start, int len)
{
    para_t *p = ctx;
    if (p->y + p->f->line_height > p->r.y + p->r.h) {
        return;
    }
    char t[160];
    if (len > (int)sizeof(t) - 1) {
        len = (int)sizeof(t) - 1;
    }
    memcpy(t, start, (size_t)len);
    t[len] = 0;
    int x = p->r.x;
    if (p->center) {
        x += (p->r.w - ui_text_width(p->f, t)) / 2;
    }
    ui_text_draw_n(p->f, x, p->y, t, len, p->c);
    p->y += p->f->line_height;
    p->n++;
}

int ui_draw_text_para(const ui_font_t *f, ui_rect_t r, const char *s, ui_color_t c, bool center)
{
    para_t p = {f, r, c, center, r.y, 0};
    ui_text_wrap(f, tr_fixed(s), r.w, para_line, &p);
    return p.n;
}

void ui_draw_bell(int x, int y, bool crossed, ui_color_t c, ui_color_t bg)
{
    ui_fb_fill_rect(x + 3, y, 2, 1, c);
    ui_fb_fill_rect(x + 2, y + 1, 4, 1, c);
    ui_fb_fill_rect(x + 1, y + 2, 6, 4, c);
    ui_fb_fill_rect(x, y + 6, 8, 2, c);
    ui_fb_fill_rect(x + 3, y + 8, 2, 1, c);
    if (crossed) {
        for (int i = -1; i <= 1; i++) { /* a gap on each side, so that it shows on the bell */
            ui_fb_line(x - 1 + i, y + 9, x + 9 + i, y - 1, i ? bg : c);
        }
        ui_fb_line(x - 1, y + 9, x + 9, y - 1, c);
    }
}

void ui_draw_title(const char *title)
{
    const ui_font_t *f = &ui_font_bold;
    int tw = ui_text_width(f, title ? title : "");
    int tab_w = tw + 12;
    ui_fb_fill_rect(0, 0, ui_fb_width(), UI_TITLE_H, ui_role(UI_ROLE_FORM_BG));
    /* Tab with rounded top corners (the bottom corners fall outside the clip). */
    ui_rect_t old = ui_fb_get_clip();
    ui_rect_t clip = ui_rect_intersect(old, ui_rect(0, 0, ui_fb_width(), UI_TITLE_H));
    ui_fb_set_clip(&clip);
    ui_fill_round_rect(ui_rect(0, 0, tab_w, UI_TITLE_H + 4), 3, ui_role(UI_ROLE_TITLE_BG));
    ui_fb_set_clip(&old);
    ui_fb_fill_rect(0, UI_TITLE_H - 2, ui_fb_width(), 2, ui_role(UI_ROLE_TITLE_BG));
    if (title) {
        ui_text_draw(f, 6, ui_text_center_y(f, 0, UI_TITLE_H - 1), title,
                     ui_role(UI_ROLE_TITLE_TEXT));
    }
}
