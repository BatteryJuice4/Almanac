/* test_fb.c — framebuffer primitives, clipping, dirty rows, mono mapping. */
#include <string.h>

#include "test.h"
#include "ui/fb.h"

extern int g_fake_flush_calls, g_fake_flush_y0, g_fake_flush_y1;

/* Every primitive, at random places and clips, against the same thing done a pixel at a
 * time. */
static uint32_t s_rnd = 7;
static int rnd(int n)
{
    s_rnd = s_rnd * 1103515245u + 12345u;
    return (int)((s_rnd >> 8) % (uint32_t)n);
}

static void test_against_pixels(void)
{
    static uint8_t want[HAL_LCD_MAX_WIDTH * HAL_LCD_MAX_HEIGHT / 2];
    size_t size = (size_t)ui_fb_width() * (size_t)ui_fb_height() / 2;
    int bad = 0, undirty = 0;
    for (int t = 0; t < 3000; t++) {
        uint8_t bits[40 * 5];
        for (size_t i = 0; i < sizeof(bits); i++) {
            bits[i] = (uint8_t)(rnd(256) & rnd(256));
        }
        ui_rect_t clip = {(int16_t)rnd(200), (int16_t)rnd(200), (int16_t)(1 + rnd(120)), (int16_t)(1 + rnd(150))};
        int x = rnd(260) - 20, y = rnd(260) - 20, w = 1 + rnd(40), h = 1 + rnd(40), kind = t % 5;
        ui_color_t c = (ui_color_t)rnd(8);
        memcpy(want, ui_fb_pixels(), size); /* put back after drawing a pixel at a time */
        ui_fb_set_clip(&clip);
        for (int yy = 0; yy < h; yy++) {
            for (int xx = 0; xx < w; xx++) {
                int px = x + xx, py = y + yy;
                bool on = kind == 0   ? (bits[yy * 5 + xx / 8] >> (7 - xx % 8)) & 1
                          : kind == 1 ? ((px + py) & 1) == 0
                          : kind == 2 ? true
                                      : yy == 0;
                if (on) {
                    ui_fb_set_pixel(px, py, kind == 4 ? (ui_color_t)(bits[xx] & 7) : c);
                }
            }
        }
        static uint8_t slow[sizeof(want)];
        memcpy(slow, ui_fb_pixels(), size);
        memcpy((void *)(uintptr_t)ui_fb_pixels(), want, size);
        ui_fb_flush(); /* nothing dirty */
        if (kind == 0) {
            ui_fb_bitmap(x, y, bits, w, h, 5, c);
        } else if (kind == 1) {
            ui_fb_fill_dither(x, y, w, h, c);
        } else if (kind == 2) {
            ui_fb_fill_rect(x, y, w, h, c);
        } else if (kind == 4) {
            uint8_t colors[40];
            for (int i = 0; i < w; i++) {
                colors[i] = bits[i] & 7;
            }
            ui_fb_pixels_row(x, y, w, colors);
        } else {
            ui_fb_line(x + w - 1, y, x, y, c);
        }
        bad += memcmp(slow, ui_fb_pixels(), size) != 0;
        undirty += memcmp(slow, want, size) != 0 && !ui_fb_is_dirty();
        ui_fb_set_clip(NULL);
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(undirty, 0);
}

int main(void)
{
    ui_fb_init();
    CHECK(ui_fb_is_dirty());
    ui_fb_flush();
    CHECK_EQ(g_fake_flush_calls, 1);
    CHECK_EQ(g_fake_flush_y0, 0);
    CHECK_EQ(g_fake_flush_y1, ui_fb_height() - 1);
    CHECK(!ui_fb_is_dirty());

    /* Starts white. */
    CHECK_EQ(ui_fb_get_pixel(0, 0), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(239, 399), UI_WHITE);

    /* Odd/even nibble packing. */
    ui_fb_set_pixel(3, 5, UI_RED);
    ui_fb_set_pixel(4, 5, UI_BLUE);
    CHECK_EQ(ui_fb_get_pixel(3, 5), UI_RED);
    CHECK_EQ(ui_fb_get_pixel(4, 5), UI_BLUE);
    CHECK_EQ(ui_fb_get_pixel(2, 5), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(5, 5), UI_WHITE);
    ui_fb_flush();
    CHECK_EQ(g_fake_flush_y0, 5);
    CHECK_EQ(g_fake_flush_y1, 5);

    /* Fill with odd start and odd width, then check edges. */
    ui_fb_fill_rect(7, 100, 5, 3, UI_GREEN); /* x 7..11, y 100..102 */
    CHECK_EQ(ui_fb_get_pixel(6, 100), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(7, 100), UI_GREEN);
    CHECK_EQ(ui_fb_get_pixel(11, 102), UI_GREEN);
    CHECK_EQ(ui_fb_get_pixel(12, 102), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(9, 103), UI_WHITE);
    ui_fb_flush();
    CHECK_EQ(g_fake_flush_y0, 100);
    CHECK_EQ(g_fake_flush_y1, 102);

    /* Clipping: off-screen draws do nothing and do not crash. */
    ui_fb_fill_rect(-10, -10, 5, 5, UI_BLACK);
    ui_fb_set_pixel(240, 0, UI_BLACK);
    ui_fb_set_pixel(0, 400, UI_BLACK);
    CHECK(!ui_fb_is_dirty());
    ui_fb_fill_rect(230, 395, 50, 50, UI_BLACK); /* partially visible */
    CHECK_EQ(ui_fb_get_pixel(239, 399), UI_BLACK);
    CHECK_EQ(ui_fb_get_pixel(229, 399), UI_WHITE);

    /* Line endpoints are drawn. */
    ui_fb_line(10, 200, 50, 220, UI_MAGENTA);
    CHECK_EQ(ui_fb_get_pixel(10, 200), UI_MAGENTA);
    CHECK_EQ(ui_fb_get_pixel(50, 220), UI_MAGENTA);

    /* Mono mapping: only white stays white. */
    for (int c = 0; c < UI_COLOR_COUNT; c++) {
        CHECK_EQ(ui_color_resolve((ui_color_t)c, true), c);
        CHECK_EQ(ui_color_resolve((ui_color_t)c, false), c == UI_WHITE ? UI_WHITE : UI_BLACK);
    }
    CHECK_EQ(ui_color_rgb(UI_YELLOW), 0xFFFF00);

    /* Mode switch marks the whole screen dirty. */
    ui_fb_flush();
    ui_set_color_mode(true);
    CHECK(ui_fb_is_dirty());
    ui_fb_flush();
    CHECK_EQ(g_fake_flush_y0, 0);
    CHECK_EQ(g_fake_flush_y1, ui_fb_height() - 1);

    /* Two separate changes flush as two runs, not everything in between. */
    int calls = g_fake_flush_calls;
    ui_fb_set_pixel(0, 10, UI_BLACK);
    ui_fb_fill_rect(0, 300, 4, 2, UI_BLACK);
    ui_fb_flush();
    CHECK_EQ(g_fake_flush_calls, calls + 2);
    CHECK_EQ(g_fake_flush_y0, 300); /* last run */
    CHECK_EQ(g_fake_flush_y1, 301);

    /* Clip rectangle. */
    ui_fb_clear(UI_WHITE);
    ui_fb_flush();
    ui_rect_t clip = {20, 20, 10, 10};
    ui_fb_set_clip(&clip);
    ui_fb_fill_rect(0, 0, 100, 100, UI_BLACK);
    ui_fb_set_pixel(5, 5, UI_BLACK);
    ui_fb_line(0, 25, 100, 25, UI_RED);
    CHECK_EQ(ui_fb_get_pixel(19, 20), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(20, 20), UI_BLACK);
    CHECK_EQ(ui_fb_get_pixel(29, 29), UI_BLACK);
    CHECK_EQ(ui_fb_get_pixel(30, 29), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(5, 5), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(25, 25), UI_RED);
    CHECK_EQ(ui_fb_get_pixel(31, 25), UI_WHITE);
    ui_fb_flush();
    CHECK_EQ(g_fake_flush_y0, 20);
    CHECK_EQ(g_fake_flush_y1, 29);
    ui_rect_t got = ui_fb_get_clip();
    CHECK_EQ(got.x, 20);
    CHECK_EQ(got.w, 10);
    ui_rect_t off = {230, 390, 50, 50}; /* clamped to the screen */
    ui_fb_set_clip(&off);
    got = ui_fb_get_clip();
    CHECK_EQ(got.w, 10);
    CHECK_EQ(got.h, 10);
    ui_fb_set_clip(NULL);
    got = ui_fb_get_clip();
    CHECK_EQ(got.w, ui_fb_width());
    CHECK_EQ(got.h, ui_fb_height());

    /* Rect intersection. */
    ui_rect_t a = {0, 0, 10, 10}, b = {5, 8, 10, 10};
    ui_rect_t i = ui_rect_intersect(a, b);
    CHECK_EQ(i.x, 5);
    CHECK_EQ(i.y, 8);
    CHECK_EQ(i.w, 5);
    CHECK_EQ(i.h, 2);
    ui_rect_t far = {50, 50, 1, 1};
    CHECK_EQ(ui_rect_intersect(a, far).w, 0);

    /* 1-bit bitmap: set bits drawn, clear bits transparent, MSB first, odd width. */
    ui_fb_clear(UI_GREEN);
    static const uint8_t bits[] = {0xA0, 0x80, /* row 0: 1010 0000 1 */
                                   0x40, 0x00}; /* row 1: 0100 0000 0 */
    ui_fb_bitmap(100, 100, bits, 9, 2, 2, UI_BLUE);
    CHECK_EQ(ui_fb_get_pixel(100, 100), UI_BLUE);
    CHECK_EQ(ui_fb_get_pixel(101, 100), UI_GREEN);
    CHECK_EQ(ui_fb_get_pixel(102, 100), UI_BLUE);
    CHECK_EQ(ui_fb_get_pixel(108, 100), UI_BLUE);
    CHECK_EQ(ui_fb_get_pixel(101, 101), UI_BLUE);
    CHECK_EQ(ui_fb_get_pixel(100, 101), UI_GREEN);

    /* Dither: pixels with even x + y, so adjacent fills line up. */
    ui_fb_clear(UI_WHITE);
    ui_fb_fill_dither(11, 11, 4, 4, UI_BLACK);
    CHECK_EQ(ui_fb_get_pixel(11, 11), UI_BLACK);
    CHECK_EQ(ui_fb_get_pixel(12, 11), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(11, 12), UI_WHITE);
    CHECK_EQ(ui_fb_get_pixel(12, 12), UI_BLACK);
    CHECK_EQ(ui_fb_get_pixel(15, 15), UI_WHITE); /* outside */

    test_against_pixels();
    TEST_MAIN_END();
}
