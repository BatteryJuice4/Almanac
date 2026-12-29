/*
 * volbar.c — the volume bar (volbar.h).
 */
#include "ui/volbar.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

#define MARGIN 4   /* from the screen's right side */
#define TOP    22  /* below the title row */
#define COL_W  30  /* one volume's column */
#define BAR_H  150 /* the column's height */
#define HEAD   16  /* the name over the columns, all shown */
#define ICON   12
#define TRACK_W 9
#define TRACK_TOP 22 /* from the column's top */
#define TRACK_BOT 18 /* from its bottom: the number */

static vol_kind_t s_kinds[VOL_KINDS];
static int s_n;           /* columns: 1, or every kind */
static int s_mark;        /* the column marked (its name on top, all shown) */
static bool s_shown, s_all, s_unflushed, s_eating;
static int s_drag = -1;   /* the column being dragged */
static uint64_t s_until;
static ui_rect_t s_r;     /* the bar's place; what is under it is saved */

/* 12 x 12 icons, a row a number (bit 11 left). */
static const uint16_t k_icon[VOL_KINDS][ICON] = {
    /* media: a note */
    {0x03C, 0x03F, 0x033, 0x030, 0x030, 0x030, 0x030, 0x1F0, 0x3F0, 0x3F0, 0x1E0, 0x000},
    /* notifications: a bell */
    {0x060, 0x0F0, 0x1F8, 0x1F8, 0x1F8, 0x1F8, 0x3FC, 0x3FC, 0x7FE, 0x000, 0x060, 0x000},
    /* calls: a handset */
    {0x700, 0xF00, 0xF00, 0xE00, 0x600, 0x700, 0x380, 0x1C0, 0x0E6, 0x07F, 0x03F, 0x01E},
    /* ring: a handset with waves */
    {0x700, 0xF09, 0xF04, 0xE12, 0x60A, 0x70A, 0x380, 0x1C0, 0x0E6, 0x07F, 0x03F, 0x01E},
    /* alarms: a clock */
    {0x9F9, 0x606, 0x462, 0x862, 0x862, 0x87A, 0x87A, 0x802, 0x402, 0x606, 0x1F8, 0x606},
};

static void *area(size_t *cap)
{
    size_t size = 0;
    void *a = hal_volbar_area(&size);
    *cap = a ? size : 0;
    return a;
}

static ui_rect_t place(int n)
{
    int w = n * COL_W + (n > 1 ? 6 : 0), h = BAR_H + (n > 1 ? HEAD : 0);
    int maxh = ui_app_height() - TOP - 2;
    h = h > maxh ? maxh : h;
    return ui_rect(ui_fb_width() - MARGIN - w, TOP, w, h);
}

static ui_rect_t column(int i)
{
    int head = s_n > 1 ? HEAD : 0, x0 = s_r.x + (s_n > 1 ? 3 : 0);
    return ui_rect(x0 + i * COL_W, s_r.y + head, COL_W, s_r.h - head);
}

static ui_rect_t track(int i)
{
    ui_rect_t c = column(i);
    return ui_rect(c.x + (COL_W - TRACK_W) / 2, c.y + TRACK_TOP, TRACK_W,
                   c.h - TRACK_TOP - TRACK_BOT);
}

/* What is under rows of the bar into the saved copy (rows: those that changed, or all). */
static void absorb(bool all)
{
    size_t cap;
    uint8_t *px = area(&cap);
    if (!px) {
        return;
    }
    for (int y = s_r.y; y < s_r.y + s_r.h; y++) {
        if (all || ui_fb_row_dirty(y)) {
            uint8_t *row = px + (size_t)(y - s_r.y) * (size_t)s_r.w;
            for (int x = 0; x < s_r.w; x++) {
                row[x] = (uint8_t)ui_fb_get_pixel(s_r.x + x, y);
            }
        }
    }
}

static void put_back(void)
{
    size_t cap;
    uint8_t *px = area(&cap);
    if (!px) {
        return;
    }
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    for (int y = s_r.y; y < s_r.y + s_r.h; y++) {
        ui_fb_pixels_row(s_r.x, y, s_r.w, px + (size_t)(y - s_r.y) * (size_t)s_r.w);
    }
    ui_fb_set_clip(&old);
}

static void draw_icon(int x, int y, vol_kind_t k, bool crossed, ui_color_t c)
{
    for (int r = 0; r < ICON; r++) {
        for (int b = 0; b < ICON; b++) {
            if (k_icon[k][r] & (1u << (ICON - 1 - b))) {
                ui_fb_set_pixel(x + b, y + r, c);
            }
        }
    }
    if (crossed) { /* at 0: only vibration */
        for (int i = -1; i < ICON + 1; i++) {
            ui_fb_set_pixel(x + i, y + ICON - 1 - i, c);
            ui_fb_set_pixel(x + i + 1, y + ICON - 1 - i, c);
        }
    }
}

static void draw(void)
{
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), fg = ui_role(UI_ROLE_TEXT);
    ui_color_t frame = ui_role(UI_ROLE_FRAME), sel = ui_role(UI_ROLE_SELECT_BG);
    ui_fill_round_rect(s_r, 4, bg);
    ui_draw_round_rect(s_r, 4, frame);
    if (s_n > 1) {
        ui_draw_text_centered(&ui_font_bold, ui_rect(s_r.x + 2, s_r.y + 2, s_r.w - 4, HEAD - 2),
                              tr(vol_name(s_kinds[s_mark])), fg);
    }
    for (int i = 0; i < s_n; i++) {
        vol_kind_t k = s_kinds[i];
        ui_rect_t c = column(i), t = track(i);
        int v = vol_get(k);
        if (s_n > 1 && i == s_mark) {
            ui_draw_round_rect(ui_rect(c.x + 1, c.y + 1, c.w - 2, c.h - 3), 3, sel);
        }
        draw_icon(c.x + (COL_W - ICON) / 2, c.y + 5, k, v == 0 && k != VOL_MEDIA, fg);
        ui_draw_round_rect(t, 2, frame);
        int fill = (t.h - 4) * v / 100;
        if (fill > 0) {
            ui_fb_fill_rect(t.x + 2, t.y + t.h - 2 - fill, t.w - 4, fill, fg);
        }
        char num[8];
        snprintf(num, sizeof(num), "%d", v);
        ui_draw_text_centered(&ui_font_small, ui_rect(c.x, c.y + c.h - TRACK_BOT + 2, c.w, 12),
                              num, fg);
    }
    ui_fb_set_clip(&old);
}

/* Drawn now, over what is there. */
static void paint(void)
{
    if (!s_unflushed) {
        absorb(false); /* the app drew there since: that is what is under it now */
    }
    draw();
    s_unflushed = true;
}

/* ui_fb_flush's overlay: drawn again where what is under it changed. */
static void overlay(void)
{
    if (!s_shown) {
        return;
    }
    bool any = false;
    for (int y = s_r.y; y < s_r.y + s_r.h && !any; y++) {
        any = ui_fb_row_dirty(y);
    }
    if (any) {
        if (!s_unflushed) {
            absorb(false);
        }
        draw();
    }
    s_unflushed = false;
}

static void open_bar(vol_kind_t k, bool all, int ms)
{
    size_t cap;
    vol_kind_t kinds[VOL_KINDS];
    int n = all ? vol_kinds(kinds, VOL_KINDS) : 1;
    if (!all) {
        kinds[0] = k;
    }
    ui_rect_t r = place(n);
    if (!area(&cap) || (size_t)r.w * (size_t)r.h > cap) {
        return;
    }
    if (s_shown && (s_all != all || s_n != n)) {
        volbar_hide(); /* another size: what was under the old one back first */
    }
    memcpy(s_kinds, kinds, sizeof(kinds));
    s_n = n;
    s_all = all;
    s_mark = 0;
    for (int i = 0; i < n; i++) {
        s_mark = kinds[i] == k ? i : s_mark;
    }
    if (!s_shown) {
        s_r = r;
        absorb(true);
        s_shown = true;
        s_unflushed = true;
        s_drag = -1;
        ui_fb_set_vol_overlay(overlay);
        draw();
    } else {
        paint();
    }
    s_until = hal_time_ms() + (uint64_t)ms;
}

void volbar_show(vol_kind_t k)
{
    if (s_shown && s_all) { /* every volume showing: the one changed, marked */
        open_bar(k, true, VOLBAR_MS);
        return;
    }
    open_bar(k, false, VOLBAR_MS);
}

void volbar_show_all(vol_kind_t k)
{
    open_bar(k, true, VOLBAR_ALL_MS);
}

void volbar_hide(void)
{
    if (!s_shown) {
        return;
    }
    if (!s_unflushed) {
        absorb(false);
    }
    put_back();
    s_shown = false;
    s_drag = -1;
}

bool volbar_shown(void)
{
    return s_shown;
}

void volbar_reset(void)
{
    s_shown = false;
    s_drag = -1;
    s_eating = false;
}

void volbar_dialog(void)
{
    volbar_hide();
}

/* The level for a pen at y on column i's track. */
static void set_from(int i, int y)
{
    ui_rect_t t = track(i);
    int inner = t.h - 4, from_bottom = t.y + t.h - 2 - y;
    int v = from_bottom * 100 / (inner > 0 ? inner : 1);
    v = (v + 2) / 5 * 5; /* steps of 5 */
    v = v < 0 ? 0 : v > 100 ? 100 : v;
    if (v != vol_get(s_kinds[i])) {
        vol_set(s_kinds[i], v);
    }
    s_mark = i;
    paint();
}

bool volbar_pen(const evt_t *e)
{
    if (e->type == EVT_PEN_DOWN) {
        s_eating = false;
        if (!s_shown) {
            return false;
        }
        if (!ui_rect_contains(&s_r, e->pen.x, e->pen.y)) {
            volbar_hide(); /* a tap outside: it goes, and the tap with it */
            s_eating = true;
            return true;
        }
        s_until = hal_time_ms() + VOLBAR_MS + 1000;
        for (int i = 0; i < s_n; i++) {
            ui_rect_t c = column(i);
            if (!ui_rect_contains(&c, e->pen.x, e->pen.y)) {
                continue;
            }
            if (e->pen.y < c.y + TRACK_TOP - 2 && !s_all) {
                open_bar(s_kinds[i], true, VOLBAR_ALL_MS); /* the icon: every volume */
                return true;
            }
            s_drag = i;
            set_from(i, e->pen.y);
            return true;
        }
        return true;
    }
    if (s_eating) {
        s_eating = e->type != EVT_PEN_UP;
        return true;
    }
    if (!s_shown || s_drag < 0) {
        return false;
    }
    if (e->type == EVT_PEN_MOVE || e->type == EVT_PEN_UP) {
        set_from(s_drag, e->pen.y);
        s_until = hal_time_ms() + (s_all ? VOLBAR_ALL_MS : VOLBAR_MS);
        if (e->type == EVT_PEN_UP) {
            s_drag = -1;
        }
        return true;
    }
    return false;
}

int32_t volbar_wait_ms(void)
{
    if (!s_shown) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    return now >= s_until ? 0 : (int32_t)(s_until - now);
}

void volbar_tick(void)
{
    if (s_shown && s_drag < 0 && hal_time_ms() >= s_until) {
        volbar_hide();
    }
}

vol_kind_t volbar_marked(void)
{
    return s_shown && s_mark < s_n ? s_kinds[s_mark] : vol_active();
}

bool volbar_key(const evt_t *e)
{
    if (!s_shown || (e->type != EVT_KEY_DOWN && e->type != EVT_CHAR)) {
        return false;
    }
    uint16_t c = e->type == EVT_KEY_DOWN ? e->key.code : 0;
    if (c == KEY_VOL_UP || c == KEY_VOL_DOWN) {
        return false; /* the OS's: the marked volume a step */
    }
    if (c == KEY_LEFT || c == KEY_RIGHT) {
        vol_kind_t k = s_kinds[s_mark];
        if (!s_all) {
            open_bar(k, true, VOLBAR_MS); /* every volume, this one marked */
        }
        int m = s_mark + (c == KEY_RIGHT ? 1 : -1);
        s_mark = m < 0 ? 0 : m >= s_n ? s_n - 1 : m;
        paint();
        s_until = hal_time_ms() + VOLBAR_MS;
        return true;
    }
    if (c == KEY_UP || c == KEY_DOWN) {
        vol_step(s_kinds[s_mark], c == KEY_UP ? 1 : -1);
        paint();
        s_until = hal_time_ms() + VOLBAR_MS;
        return true;
    }
    volbar_hide();
    return c == KEY_BACK; /* Back only closes it; the rest goes on */
}
