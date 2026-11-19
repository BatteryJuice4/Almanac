/* test_font.c — text measuring, fitting, truncation, and word wrap. */
#include <string.h>

#include "test.h"
#include "ui/fb.h"
#include "ui/font.h"

static char s_lines[8][64];
static int s_nlines;

static void collect(void *ctx, const char *start, int len)
{
    (void)ctx;
    if (s_nlines < 8) {
        memcpy(s_lines[s_nlines], start, (size_t)len);
        s_lines[s_nlines][len] = '\0';
    }
    s_nlines++;
}

int main(void)
{
    ui_fb_init();
    const ui_font_t *f = &ui_font_std;

    /* Metrics from the font source. */
    CHECK_EQ(f->height, 14);
    CHECK_EQ(f->ascent, 11);
    CHECK_EQ(f->line_height, 16);
    CHECK_EQ(ui_font_large.height, 2 * ui_font_small.height);
    CHECK_EQ(ui_font_bold.glyphs['A' - 32].width, f->glyphs['A' - 32].width + 1);

    /* Width excludes trailing spacing; empty string is 0. */
    int a = f->glyphs['A' - 32].width;
    CHECK_EQ(ui_text_width(f, ""), 0);
    CHECK_EQ(ui_text_width(f, "A"), a);
    CHECK_EQ(ui_text_width(f, "AA"), 2 * a + 1);
    CHECK_EQ(ui_text_width_n(f, "AAAA", 2), 2 * a + 1);

    /* Unknown bytes measure like '?'. */
    CHECK_EQ(ui_text_width(f, "\x80"), ui_text_width(f, "?"));

    /* Fit. */
    CHECK_EQ(ui_text_fit(f, "AAAA", 2 * a + 1), 2);
    CHECK_EQ(ui_text_fit(f, "AAAA", 2 * a), 1);
    CHECK_EQ(ui_text_fit(f, "AAAA", 1000), 4);

    /* Drawing returns the end x and puts ink inside the line box. */
    ui_fb_clear(UI_WHITE);
    int end = ui_text_draw(f, 10, 20, "I", UI_BLACK);
    CHECK_EQ(end, 10 + f->glyphs['I' - 32].width);
    CHECK_EQ(ui_fb_get_pixel(10, 21), UI_BLACK); /* top bar of I at row 1 */
    CHECK_EQ(ui_fb_get_pixel(10, 20), UI_WHITE); /* row 0 blank */

    /* Truncation stays within max_w. */
    ui_fb_clear(UI_WHITE);
    end = ui_text_draw_trunc(f, 0, 0, "A very long string indeed", 60, UI_BLACK);
    CHECK(end <= 60);
    end = ui_text_draw_trunc(f, 0, 0, "Hi", 60, UI_BLACK);
    CHECK_EQ(end, ui_text_width(f, "Hi"));

    /* Wrap: breaks at spaces, honors \n, breaks long words, trims trailing spaces. */
    s_nlines = 0;
    int w = ui_text_width(f, "one two");
    CHECK_EQ(ui_text_wrap(f, "one two three", w, collect, NULL), 2);
    CHECK(strcmp(s_lines[0], "one two") == 0);
    CHECK(strcmp(s_lines[1], "three") == 0);

    s_nlines = 0;
    CHECK_EQ(ui_text_wrap(f, "a\nb", 200, collect, NULL), 2);
    CHECK(strcmp(s_lines[0], "a") == 0);
    CHECK(strcmp(s_lines[1], "b") == 0);

    s_nlines = 0;
    CHECK_EQ(ui_text_wrap(f, "MMMMMMMMMM", ui_text_width(f, "MMM"), collect, NULL), 4);
    CHECK(strcmp(s_lines[0], "MMM") == 0);
    CHECK(strcmp(s_lines[3], "M") == 0);

    s_nlines = 0;
    CHECK_EQ(ui_text_wrap(f, "x", 0, collect, NULL), 1); /* no infinite loop */

    TEST_MAIN_END();
}
