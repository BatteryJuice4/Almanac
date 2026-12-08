/*
 * wx_icons.c — the weather pictures (wx_icons.h): drawn from circles and lines at the size
 * asked, never scaled bitmaps. Outlines in the text role, so mono shows clean black on
 * white; color adds a yellow sun, blue rain, cyan snow and a red bolt.
 */
#include "apps/weather/wx_icons.h"

#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

typedef struct {
    int x, y, s;     /* the box */
    ui_color_t k, p; /* ink and paper */
    bool color;
} pen_t;

/* Percent of the box */
#define PX(pn, f) ((pn)->x + ((f) * (pn)->s + 50) / 100)
#define PY(pn, f) ((pn)->y + ((f) * (pn)->s + 50) / 100)
#define PS(pn, f) (((f) * (pn)->s + 50) / 100)

static ui_color_t tint(const pen_t *pn, ui_color_t c)
{
    return pn->color ? c : pn->k;
}

static void ring(const pen_t *pn, int cx, int cy, int r, ui_color_t fill)
{
    ui_fill_circle(cx, cy, r, pn->k);
    if (r >= 2) {
        ui_fill_circle(cx, cy, r - 1, fill);
    }
}

static void thick_line(const pen_t *pn, int x0, int y0, int x1, int y1, ui_color_t c)
{
    ui_fb_line(x0, y0, x1, y1, c);
    if (pn->s >= 24) {
        ui_fb_line(x0 + 1, y0, x1 + 1, y1, c);
    }
}

static void sun(const pen_t *pn, int cx, int cy, int r)
{
    /* rays: 8 directions, unit vectors in thousandths */
    static const int16_t dx[8] = {1000, 707, 0, -707, -1000, -707, 0, 707};
    static const int16_t dy[8] = {0, 707, 1000, 707, 0, -707, -1000, -707};
    int r0 = r + (pn->s >= 24 ? 3 : 2), r1 = r0 + (pn->s >= 24 ? r / 2 + 2 : 2);
    for (int i = 0; i < 8; i++) {
        thick_line(pn, cx + dx[i] * r0 / 1000, cy + dy[i] * r0 / 1000, cx + dx[i] * r1 / 1000,
                   cy + dy[i] * r1 / 1000, pn->k);
    }
    ring(pn, cx, cy, r, pn->color ? UI_YELLOW : pn->p);
}

static void moon(const pen_t *pn, int cx, int cy, int r)
{
    ui_fill_circle(cx, cy, r, pn->k);
    if (pn->color && r >= 3) {
        ui_fill_circle(cx, cy, r - 1, UI_YELLOW);
    }
    ui_fill_circle(cx + r * 55 / 100, cy - r * 35 / 100, r * 80 / 100, pn->p);
}

/* A cloud filling the box part (x0..x1, y0..y1 in percent), outlined. */
static void cloud(const pen_t *pn, int x0, int y0, int x1, int y1)
{
    int l = PX(pn, x0), r = PX(pn, x1), t = PY(pn, y0), b = PY(pn, y1);
    int w = r - l, h = b - t;
    struct {
        int cx, cy, rad;
    } bump[3] = {
        {l + w * 26 / 100, b - h * 34 / 100, h * 34 / 100},
        {l + w * 52 / 100, t + h * 46 / 100, h * 46 / 100},
        {l + w * 77 / 100, b - h * 38 / 100, h * 38 / 100},
    };
    int base_t = b - h * 34 / 100;
    for (int i = 0; i < 3; i++) {
        ui_fill_circle(bump[i].cx, bump[i].cy, bump[i].rad + 1, pn->k);
    }
    ui_fb_fill_rect(l + w * 10 / 100, base_t, w * 80 / 100, b - base_t + 1, pn->k);
    for (int i = 0; i < 3; i++) {
        ui_fill_circle(bump[i].cx, bump[i].cy, bump[i].rad, pn->p);
    }
    ui_fb_fill_rect(l + w * 10 / 100 + 1, base_t, w * 80 / 100 - 2, b - base_t, pn->p);
}

static void drops(const pen_t *pn, int n, int y0)
{
    ui_color_t c = tint(pn, UI_BLUE);
    int len = PS(pn, 18) < 2 ? 2 : PS(pn, 18);
    for (int i = 0; i < n; i++) {
        int x = PX(pn, 28 + i * (n > 3 ? 13 : 20));
        int y = PY(pn, y0 + (i % 2) * 8);
        thick_line(pn, x, y, x - len / 2, y + len, c);
    }
}

static void flake(const pen_t *pn, int cx, int cy)
{
    ui_color_t c = tint(pn, UI_CYAN);
    int r = pn->s >= 24 ? 3 : 1;
    ui_fb_hline(cx - r, cy, 2 * r + 1, c);
    ui_fb_vline(cx, cy - r, 2 * r + 1, c);
    if (pn->s >= 24) {
        ui_fb_line(cx - 2, cy - 2, cx + 2, cy + 2, c);
        ui_fb_line(cx - 2, cy + 2, cx + 2, cy - 2, c);
    }
}

static void bolt(const pen_t *pn)
{
    ui_color_t c = tint(pn, UI_RED);
    int x0 = PX(pn, 56), y0 = PY(pn, 56), x1 = PX(pn, 42), y1 = PY(pn, 76), x2 = PX(pn, 56),
        y2 = PY(pn, 76), x3 = PX(pn, 40), y3 = PY(pn, 98);
    thick_line(pn, x0, y0, x1, y1, c);
    thick_line(pn, x1, y1, x2, y2, c);
    thick_line(pn, x2, y2, x3, y3, c);
    if (pn->s >= 24) {
        thick_line(pn, x0 + 1, y0, x1 + 1, y1, c);
        thick_line(pn, x2 + 1, y2, x3 + 1, y3, c);
    }
}

static void wind(const pen_t *pn)
{
    static const int8_t ys[3] = {30, 50, 70};
    static const int8_t ends[3] = {78, 92, 66};
    for (int i = 0; i < 3; i++) {
        int y = PY(pn, ys[i]), x0 = PX(pn, 6), x1 = PX(pn, ends[i]);
        ui_fb_hline(x0, y, x1 - x0, pn->k);
        if (pn->s >= 24) {
            ui_fb_hline(x0, y + 1, x1 - x0, pn->k);
            /* a curl at the end */
            int r = PS(pn, 7);
            ui_fb_vline(x1, y - r, r + 2, pn->k);
            ui_fb_hline(x1 - r, y - r, r + 1, pn->k);
        } else {
            ui_fb_set_pixel(x1, y - 1, pn->k);
        }
    }
}

void wx_icon_draw(wx_cond_t c, bool night, int x, int y, int size, bool sel)
{
    pen_t pn = {x,
                y,
                size,
                ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT),
                ui_role(sel ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG),
                ui_theme_is_color() && !sel};
    pen_t *p = &pn;
    switch (c) {
    case WX_CLEAR:
        if (night) {
            moon(p, PX(p, 50), PY(p, 50), PS(p, 34));
        } else {
            sun(p, PX(p, 50), PY(p, 50), PS(p, 22));
        }
        break;
    case WX_PARTLY:
    case WX_SHOWERS:
        if (night) {
            moon(p, PX(p, 34), PY(p, 30), PS(p, 22));
        } else {
            sun(p, PX(p, 34), PY(p, 32), PS(p, 15));
        }
        if (c == WX_PARTLY) {
            cloud(p, 22, 42, 100, 88);
        } else {
            cloud(p, 22, 34, 100, 70);
            drops(p, 2, 76);
        }
        break;
    case WX_CLOUDY:
        cloud(p, 0, 22, 100, 80);
        break;
    case WX_FOG:
        cloud(p, 6, 4, 94, 54);
        for (int i = 0; i < 3; i++) {
            int yy = PY(p, 66 + i * 13);
            if (size >= 24) {
                ui_fb_hline(PX(p, 8 + (i % 2) * 8), yy, PS(p, 80), p->k);
                ui_fb_hline(PX(p, 8 + (i % 2) * 8), yy + 1, PS(p, 80), p->k);
            } else {
                ui_draw_dotted_hline(PX(p, 6), yy, PS(p, 88), p->k);
            }
        }
        break;
    case WX_DRIZZLE:
    case WX_RAIN:
    case WX_HEAVY_RAIN:
        cloud(p, 0, 4, 100, 60);
        if (c == WX_DRIZZLE) {
            for (int i = 0; i < 3; i++) {
                ui_fill_circle(PX(p, 30 + i * 20), PY(p, 74 + (i % 2) * 12), size >= 24 ? 2 : 0,
                               tint(p, UI_BLUE));
            }
        } else {
            drops(p, c == WX_HEAVY_RAIN ? 5 : 3, 66);
        }
        break;
    case WX_SLEET:
        cloud(p, 0, 4, 100, 60);
        drops(p, 1, 68); /* a drop, a flake, a drop */
        flake(p, PX(p, 52), PY(p, 82));
        {
            pen_t q = pn;
            q.x += PS(p, 44);
            drops(&q, 1, 68);
        }
        break;
    case WX_SNOW:
        cloud(p, 0, 4, 100, 60);
        flake(p, PX(p, 28), PY(p, 76));
        flake(p, PX(p, 52), PY(p, 88));
        flake(p, PX(p, 76), PY(p, 76));
        break;
    case WX_THUNDER:
        cloud(p, 0, 4, 100, 58);
        bolt(p);
        break;
    case WX_WIND:
        wind(p);
        break;
    default: {
        const ui_font_t *f = size >= 24 ? &ui_font_large : &ui_font_bold;
        ui_draw_text_centered(f, ui_rect(x, y, size, size), "?", p->k);
        break;
    }
    }
}
