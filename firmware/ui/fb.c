#include "ui/toast.h"
#include "ui/fb.h"

#include "hal.h"
#include "os/os.h"

#include <stdlib.h>
#include <string.h>

static uint8_t s_fb[HAL_LCD_MAX_WIDTH * HAL_LCD_MAX_HEIGHT / 2];
static uint32_t s_dirty[(HAL_LCD_MAX_HEIGHT + 31) / 32];      /* one bit per row */
static int s_w = HAL_LCD_MAX_WIDTH, s_h = HAL_LCD_MAX_HEIGHT; /* the panel's, from init */
static int s_app_h = UI_DESIGN_H;
static bool s_any_dirty;
static bool s_color_mode = false;

/* The save-behind buffer is the HAL's (hal_ui_save_area(): PSRAM on boards with it). */
static uint8_t *s_save;
#define SAVES 4 /* a menu over a dialog over another */
static struct {
    int y0, y1;
    size_t at; /* in s_save */
} s_saves[SAVES];
static int s_save_n; /* how many are kept, the newest last */

/* Clip rectangle as half-open bounds. */
static int s_cx0, s_cy0, s_cx1 = HAL_LCD_MAX_WIDTH, s_cy1 = HAL_LCD_MAX_HEIGHT;

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int mini(int a, int b)
{
    return a < b ? a : b;
}

static inline int maxi(int a, int b)
{
    return a > b ? a : b;
}

ui_rect_t ui_rect_intersect(ui_rect_t a, ui_rect_t b)
{
    int x0 = maxi(a.x, b.x), y0 = maxi(a.y, b.y);
    int x1 = mini(a.x + a.w, b.x + b.w), y1 = mini(a.y + a.h, b.y + b.h);
    ui_rect_t r = {(int16_t)x0, (int16_t)y0, 0, 0};
    if (x1 > x0 && y1 > y0) {
        r.w = (int16_t)(x1 - x0);
        r.h = (int16_t)(y1 - y0);
    }
    return r;
}

int ui_fb_width(void)
{
    return s_w;
}

int ui_fb_height(void)
{
    return s_h;
}

/* The app area's height on a w x h panel with `pitch_um` pixels: square if that leaves a
 * silkscreen 18-30 mm tall (at least 64 rows), otherwise as close as that range allows,
 * and never shorter than the forms' design height. */
int ui_app_height_for(int w, int h, int pitch_um)
{
    int silk = h - w;
    if (pitch_um > 0) {
        int lo = (18000 + pitch_um / 2) / pitch_um, hi = (30000 + pitch_um / 2) / pitch_um;
        silk = clampi(silk, lo, hi);
    }
    silk = clampi(silk, 64, h - UI_DESIGN_H);
    return h - silk;
}

int ui_app_height(void)
{
    return s_app_h;
}

void ui_fb_init(void)
{
    const hal_lcd_info_t *lcd = hal_lcd_info();
    s_w = lcd->width > 0 && lcd->width <= HAL_LCD_MAX_WIDTH ? lcd->width : HAL_LCD_MAX_WIDTH;
    s_h = lcd->height > UI_DESIGN_H && lcd->height <= HAL_LCD_MAX_HEIGHT ? lcd->height
                                                                         : HAL_LCD_MAX_HEIGHT;
    s_w &= ~1; /* two pixels per byte */
    s_app_h = ui_app_height_for(s_w, s_h, lcd->pitch_um);
    s_save_n = 0; /* (a restart in the middle of a dialog) */
    memset(s_fb, (UI_WHITE << 4) | UI_WHITE, sizeof(s_fb));
    ui_fb_set_clip(NULL);
    ui_fb_mark_all_dirty();
}

const uint8_t *ui_fb_pixels(void)
{
    return s_fb;
}

/* ---- Dirty rows ------------------------------------------------------------------------ */

void ui_fb_mark_dirty(int y0, int y1)
{
    y0 = clampi(y0, 0, s_h - 1);
    y1 = clampi(y1, 0, s_h - 1);
    if (y0 > y1) {
        return;
    }
    uint32_t first = ~0u << (y0 & 31), last = ~0u >> (31 - (y1 & 31));
    int w0 = y0 >> 5, w1 = y1 >> 5;
    if (w0 == w1) {
        s_dirty[w0] |= first & last;
    } else {
        s_dirty[w0] |= first;
        for (int w = w0 + 1; w < w1; w++) {
            s_dirty[w] = ~0u;
        }
        s_dirty[w1] |= last;
    }
    s_any_dirty = true;
}

void ui_fb_mark_all_dirty(void)
{
    ui_fb_mark_dirty(0, s_h - 1);
}

bool ui_fb_is_dirty(void)
{
    return s_any_dirty;
}

static inline bool row_dirty(int y)
{
    return (s_dirty[y >> 5] >> (y & 31)) & 1u;
}

static void (*s_overlay)(void);

void ui_fb_set_overlay(void (*fn)(void))
{
    s_overlay = fn;
}

bool ui_fb_row_dirty(int y)
{
    return y >= 0 && y < s_h && row_dirty(y);
}

void ui_fb_flush(void)
{
    if (!s_any_dirty || os_background()) {
        return; /* a background run draws, but nobody sees it: the screen stays dark */
    }
    if (s_overlay) {
        s_overlay(); /* over what was drawn: it marks its own rows */
    }
    bool present = hal_lcd_present();
    int y = 0;
    if (hal_lcd_info()->turned) {
        int last = s_h - 1;
        while (!row_dirty(y)) { /* s_any_dirty: there is one */
            y++;
        }
        while (!row_dirty(last)) {
            last--;
        }
        if (present) {
            hal_lcd_flush(s_fb, y, last);
        }
        y = s_h;
    }
    while (y < s_h) {
        if (!row_dirty(y)) {
            y++;
            continue;
        }
        int start = y;
        while (y < s_h && row_dirty(y)) {
            y++;
        }
        if (present) {
            hal_lcd_flush(s_fb, start, y - 1);
        }
    }
    memset(s_dirty, 0, sizeof(s_dirty));
    s_any_dirty = false;
}

void ui_fb_flush_soon(bool more)
{
    static uint64_t shown_ms;
    uint64_t now = hal_time_ms();
    if (more && now - shown_ms < FLUSH_LATEST_MS) {
        return; /* the next event is waiting: show both at once */
    }
    ui_fb_flush();
    shown_ms = hal_time_ms();
}

/* ---- Clipping -------------------------------------------------------------------------- */

void ui_fb_set_clip(const ui_rect_t *r)
{
    if (!r) {
        s_cx0 = 0;
        s_cy0 = 0;
        s_cx1 = s_w;
        s_cy1 = s_h;
        return;
    }
    s_cx0 = clampi(r->x, 0, s_w);
    s_cy0 = clampi(r->y, 0, s_h);
    s_cx1 = clampi(r->x + r->w, s_cx0, s_w);
    s_cy1 = clampi(r->y + r->h, s_cy0, s_h);
}

ui_rect_t ui_fb_get_clip(void)
{
    ui_rect_t r = {(int16_t)s_cx0, (int16_t)s_cy0, (int16_t)(s_cx1 - s_cx0),
                   (int16_t)(s_cy1 - s_cy0)};
    return r;
}

static inline bool in_clip(int x, int y)
{
    return x >= s_cx0 && x < s_cx1 && y >= s_cy0 && y < s_cy1;
}

/* ---- Pixels ---------------------------------------------------------------------------- */

static inline void put(int x, int y, ui_color_t c)
{
    uint8_t *p = &s_fb[(y * s_w + x) >> 1];
    if (x & 1) {
        *p = (uint8_t)((*p & 0x0F) | ((c & 0x0F) << 4));
    } else {
        *p = (uint8_t)((*p & 0xF0) | (c & 0x0F));
    }
}

void ui_fb_set_pixel(int x, int y, ui_color_t c)
{
    if (!in_clip(x, y)) {
        return;
    }
    put(x, y, c);
    ui_fb_mark_dirty(y, y);
}

void ui_fb_pixels_row(int x, int y, int w, const uint8_t *colors)
{
    int x0 = x < s_cx0 ? s_cx0 : x, x1 = x + w > s_cx1 ? s_cx1 : x + w;
    if (y < s_cy0 || y >= s_cy1 || x0 >= x1) {
        return;
    }
    colors += x0 - x;
    ui_fb_mark_dirty(y, y);
    if (x0 & 1) {
        put(x0++, y, *colors++);
    }
    uint8_t *p = &s_fb[(y * s_w + x0) >> 1];
    for (; x0 + 2 <= x1; x0 += 2, colors += 2) {
        *p++ = (uint8_t)((colors[0] & 0x0F) | colors[1] << 4);
    }
    if (x0 < x1) {
        put(x0, y, *colors);
    }
}

ui_color_t ui_fb_get_pixel(int x, int y)
{
    if ((unsigned)x >= (unsigned)s_w || (unsigned)y >= (unsigned)s_h) {
        return UI_WHITE;
    }
    uint8_t b = s_fb[(y * s_w + x) >> 1];
    return (ui_color_t)((x & 1) ? (b >> 4) : (b & 0x0F));
}

/* Clip a rectangle to half-open bounds; returns false if nothing is visible. */
static bool clip_rect(int x, int y, int w, int h, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = clampi(x, s_cx0, s_cx1);
    *y0 = clampi(y, s_cy0, s_cy1);
    *x1 = clampi(x + w, s_cx0, s_cx1);
    *y1 = clampi(y + h, s_cy0, s_cy1);
    return *x0 < *x1 && *y0 < *y1 && w > 0 && h > 0;
}

void ui_fb_fill_rect(int x, int y, int w, int h, ui_color_t c)
{
    int x0, y0, x1, y1;
    if (!clip_rect(x, y, w, h, &x0, &y0, &x1, &y1)) {
        return;
    }
    uint8_t pair = (uint8_t)(((c & 0x0F) << 4) | (c & 0x0F));
    for (int yy = y0; yy < y1; yy++) {
        int xx = x0;
        if (xx & 1) {
            put(xx++, yy, c);
        }
        int pairs = (x1 - xx) / 2;
        if (pairs > 0) {
            memset(&s_fb[(yy * s_w + xx) >> 1], pair, (size_t)pairs);
            xx += pairs * 2;
        }
        if (xx < x1) {
            put(xx, yy, c);
        }
    }
    ui_fb_mark_dirty(y0, y1 - 1);
}

void ui_fb_fill_dither(int x, int y, int w, int h, ui_color_t c)
{
    int x0, y0, x1, y1;
    if (!clip_rect(x, y, w, h, &x0, &y0, &x1, &y1)) {
        return;
    }
    for (int yy = y0; yy < y1; yy++) {
        /* One pixel of each byte: the same nibble all along the row (the width is even). */
        int xx = x0 + ((x0 + yy) & 1);
        uint8_t *p = &s_fb[(yy * s_w + xx) >> 1];
        uint8_t keep = (xx & 1) ? 0x0F : 0xF0;
        uint8_t ink = (uint8_t)((xx & 1) ? (c & 0x0F) << 4 : c & 0x0F);
        for (int n = (x1 - xx + 1) / 2; n > 0; n--, p++) {
            *p = (uint8_t)((*p & keep) | ink);
        }
    }
    ui_fb_mark_dirty(y0, y1 - 1);
}

void ui_fb_bitmap(int x, int y, const uint8_t *bits, int w, int h, int stride, ui_color_t fg)
{
    int x0, y0, x1, y1;
    if (!clip_rect(x, y, w, h, &x0, &y0, &x1, &y1)) {
        return;
    }
    /* Two bits make a byte of the framebuffer: k_pair[b1 b0], the left pixel (the first
     * bit) in the low nibble. Most bits of a glyph are blank, so pairs are looked at whole. */
    static const uint8_t k_pair[4] = {0x00, 0xF0, 0x0F, 0xFF};
    uint8_t ink = (uint8_t)(((fg & 0x0F) << 4) | (fg & 0x0F));
    for (int yy = y0; yy < y1; yy++) {
        const uint8_t *row = bits + (yy - y) * stride;
        int bx = x0 - x, left = x1 - x0;
        uint8_t *p = &s_fb[(yy * s_w + x0) >> 1];
        if (x0 & 1) {
            if (row[bx >> 3] & (0x80u >> (bx & 7))) {
                *p = (uint8_t)((*p & 0x0F) | (ink & 0xF0));
            }
            p++;
            bx++;
            left--;
        }
        while (left > 0) {
            /* the next (up to) 8 bits, first one highest */
            int n = mini(left, 8), sh = bx & 7;
            unsigned b = (unsigned)row[bx >> 3] << sh;
            if (sh + n > 8) {
                b |= row[(bx >> 3) + 1] >> (8 - sh);
            }
            b &= 0xFF00u >> n;
            b &= 0xFFu;
            for (uint8_t *q = p; b; b = (b << 2) & 0xFFu, q++) {
                uint8_t m = k_pair[b >> 6];
                *q = (uint8_t)((*q & ~m) | (ink & m));
            }
            p += 4;
            bx += 8;
            left -= 8;
        }
    }
    ui_fb_mark_dirty(y0, y1 - 1);
}

void ui_fb_hline(int x, int y, int w, ui_color_t c)
{
    ui_fb_fill_rect(x, y, w, 1, c);
}

void ui_fb_vline(int x, int y, int h, ui_color_t c)
{
    ui_fb_fill_rect(x, y, 1, h, c);
}

void ui_fb_rect(int x, int y, int w, int h, ui_color_t c)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    ui_fb_hline(x, y, w, c);
    ui_fb_hline(x, y + h - 1, w, c);
    ui_fb_vline(x, y, h, c);
    ui_fb_vline(x + w - 1, y, h, c);
}

void ui_fb_line(int x0, int y0, int x1, int y1, ui_color_t c)
{
    if (y0 == y1 || x0 == x1) {
        int x = mini(x0, x1), y = mini(y0, y1);
        ui_fb_fill_rect(x, y, abs(x1 - x0) + 1, abs(y1 - y0) + 1, c);
        return;
    }
    /* Bresenham. */
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        ui_fb_set_pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1) {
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
}

void ui_fb_clear(ui_color_t c)
{
    ui_fb_fill_rect(0, 0, s_w, s_h, c);
}

/* ---- Save-behind ----------------------------------------------------------------------- */

bool ui_fb_save_rows(int y0, int y1)
{
    ui_toast_dialog(); /* a dialog opens: the short message steps aside first */
    y0 = clampi(y0, 0, s_h - 1);
    y1 = clampi(y1, 0, s_h - 1);
    if (s_save_n >= SAVES || y1 < y0 || y1 - y0 + 1 > UI_APP_MAX_H) {
        return false;
    }
    size_t cap = 0, at = 0, need = (size_t)(y1 - y0 + 1) * s_w / 2;
    if (s_save_n > 0) { /* after the one before */
        int l = s_save_n - 1;
        at = s_saves[l].at + (size_t)(s_saves[l].y1 - s_saves[l].y0 + 1) * s_w / 2;
    }
    s_save = hal_ui_save_area(&cap);
    if (!s_save || cap < at + need) {
        return false;
    }
    memcpy(s_save + at, &s_fb[y0 * s_w / 2], need);
    s_saves[s_save_n].y0 = y0;
    s_saves[s_save_n].y1 = y1;
    s_saves[s_save_n].at = at;
    s_save_n++;
    return true;
}

void ui_fb_peek_rows(void)
{
    if (s_save_n == 0) {
        return;
    }
    int l = s_save_n - 1, y0 = s_saves[l].y0, y1 = s_saves[l].y1;
    memcpy(&s_fb[y0 * s_w / 2], s_save + s_saves[l].at, (size_t)(y1 - y0 + 1) * s_w / 2);
    ui_fb_mark_dirty(y0, y1);
}

void ui_fb_restore_rows(void)
{
    ui_fb_peek_rows();
    if (s_save_n > 0) {
        s_save_n--;
    }
}

/* ---- Color mode ------------------------------------------------------------------------ */

void ui_set_color_mode(bool color)
{
    if (color == s_color_mode) {
        return;
    }
    s_color_mode = color;
    hal_lcd_set_mode(color ? HAL_LCD_MODE_COLOR : HAL_LCD_MODE_MONO);
    ui_fb_mark_all_dirty();
}

bool ui_color_mode(void)
{
    return s_color_mode;
}
