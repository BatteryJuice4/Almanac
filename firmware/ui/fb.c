#include "ui/fb.h"

#include <stdlib.h>
#include <string.h>

static uint8_t s_fb[UI_FB_BYTES];
static int s_dirty_y0 = UI_FB_HEIGHT; /* empty range when y0 > y1 */
static int s_dirty_y1 = -1;
static bool s_color_mode = false;

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void ui_fb_init(void)
{
    memset(s_fb, (UI_WHITE << 4) | UI_WHITE, sizeof(s_fb));
    ui_fb_mark_all_dirty();
}

const uint8_t *ui_fb_pixels(void)
{
    return s_fb;
}

void ui_fb_mark_dirty(int y0, int y1)
{
    y0 = clampi(y0, 0, UI_FB_HEIGHT - 1);
    y1 = clampi(y1, 0, UI_FB_HEIGHT - 1);
    if (y0 < s_dirty_y0) {
        s_dirty_y0 = y0;
    }
    if (y1 > s_dirty_y1) {
        s_dirty_y1 = y1;
    }
}

void ui_fb_mark_all_dirty(void)
{
    s_dirty_y0 = 0;
    s_dirty_y1 = UI_FB_HEIGHT - 1;
}

bool ui_fb_is_dirty(void)
{
    return s_dirty_y0 <= s_dirty_y1;
}

static inline void put(int x, int y, ui_color_t c)
{
    uint8_t *p = &s_fb[(y * UI_FB_WIDTH + x) >> 1];
    if (x & 1) {
        *p = (uint8_t)((*p & 0x0F) | ((c & 0x0F) << 4));
    } else {
        *p = (uint8_t)((*p & 0xF0) | (c & 0x0F));
    }
}

void ui_fb_set_pixel(int x, int y, ui_color_t c)
{
    if ((unsigned)x >= UI_FB_WIDTH || (unsigned)y >= UI_FB_HEIGHT) {
        return;
    }
    put(x, y, c);
    ui_fb_mark_dirty(y, y);
}

ui_color_t ui_fb_get_pixel(int x, int y)
{
    if ((unsigned)x >= UI_FB_WIDTH || (unsigned)y >= UI_FB_HEIGHT) {
        return UI_WHITE;
    }
    uint8_t b = s_fb[(y * UI_FB_WIDTH + x) >> 1];
    return (ui_color_t)((x & 1) ? (b >> 4) : (b & 0x0F));
}

void ui_fb_fill_rect(int x, int y, int w, int h, ui_color_t c)
{
    int x0 = clampi(x, 0, UI_FB_WIDTH);
    int y0 = clampi(y, 0, UI_FB_HEIGHT);
    int x1 = clampi(x + w, 0, UI_FB_WIDTH); /* exclusive */
    int y1 = clampi(y + h, 0, UI_FB_HEIGHT);
    if (x0 >= x1 || y0 >= y1) {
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
            memset(&s_fb[(yy * UI_FB_WIDTH + xx) >> 1], pair, (size_t)pairs);
            xx += pairs * 2;
        }
        if (xx < x1) {
            put(xx, yy, c);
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
    ui_fb_fill_rect(0, 0, UI_FB_WIDTH, UI_FB_HEIGHT, c);
}

void ui_fb_flush(void)
{
    if (!ui_fb_is_dirty()) {
        return;
    }
    if (hal_lcd_present()) {
        hal_lcd_flush(s_fb, s_dirty_y0, s_dirty_y1);
    }
    s_dirty_y0 = UI_FB_HEIGHT;
    s_dirty_y1 = -1;
}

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
