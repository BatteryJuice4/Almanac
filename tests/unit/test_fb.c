/* test_fb.c — framebuffer primitives, clipping, dirty rows, mono mapping. */
#include "test.h"
#include "ui/fb.h"

extern int g_fake_flush_calls, g_fake_flush_y0, g_fake_flush_y1;

int main(void)
{
    ui_fb_init();
    CHECK(ui_fb_is_dirty());
    ui_fb_flush();
    CHECK_EQ(g_fake_flush_calls, 1);
    CHECK_EQ(g_fake_flush_y0, 0);
    CHECK_EQ(g_fake_flush_y1, UI_FB_HEIGHT - 1);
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
    CHECK_EQ(g_fake_flush_y1, UI_FB_HEIGHT - 1);

    TEST_MAIN_END();
}
