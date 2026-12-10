/* test_utf8.c — UTF-8 helpers (ui/utf8.c) and how fonts draw characters (ui/font.c). */
#include <string.h>

#include "test.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/utf8.h"

static void test_decode(void)
{
    int len;
    CHECK_EQ(utf8_decode("A", -1, &len), 'A');
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xC3\xA9", -1, &len), 0xE9); /* é */
    CHECK_EQ(len, 2);
    CHECK_EQ(utf8_decode("\xE2\x82\xAC", -1, &len), 0x20AC); /* € */
    CHECK_EQ(len, 3);
    CHECK_EQ(utf8_decode("\xF0\x9F\x98\x80", -1, &len), 0x1F600);
    CHECK_EQ(len, 4);
    CHECK_EQ(utf8_decode("", -1, &len), 0);
    CHECK_EQ(len, 0);
    CHECK_EQ(utf8_decode("A", 0, &len), 0);
    CHECK_EQ(len, 0);

    /* Bad bytes: one character U+FFFD, one byte long. */
    CHECK_EQ(utf8_decode("\x80", -1, &len), UTF8_BAD); /* lone continuation */
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xC3", -1, &len), UTF8_BAD); /* cut off by the NUL */
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xC3\xA9", 1, &len), UTF8_BAD); /* cut off by n */
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xC0\xAF", -1, &len), UTF8_BAD); /* overlong '/' */
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xE0\x80\xAF", -1, &len), UTF8_BAD); /* overlong, 3 bytes */
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xED\xA0\x80", -1, &len), UTF8_BAD); /* a surrogate */
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xF4\x90\x80\x80", -1, &len), UTF8_BAD); /* past U+10FFFF */
    CHECK_EQ(len, 1);
    CHECK_EQ(utf8_decode("\xFF", -1, &len), UTF8_BAD);
    CHECK_EQ(len, 1);
}

static void test_encode(void)
{
    char b[4];
    CHECK_EQ(utf8_encode('A', b), 1);
    CHECK_EQ(utf8_encode(0xE9, b), 2);
    CHECK(!memcmp(b, "\xC3\xA9", 2));
    CHECK_EQ(utf8_encode(0x20AC, b), 3);
    CHECK(!memcmp(b, "\xE2\x82\xAC", 3));
    CHECK_EQ(utf8_encode(0x1F600, b), 4);
    CHECK(!memcmp(b, "\xF0\x9F\x98\x80", 4));
    CHECK_EQ(utf8_encode(0xD800, b), 3); /* a surrogate is written as U+FFFD */
    CHECK(!memcmp(b, "\xEF\xBF\xBD", 3));
    for (uint32_t cp = 1; cp < 0x11000; cp += 7) { /* round trips */
        int n = utf8_encode(cp, b), len;
        uint32_t back = utf8_decode(b, n, &len);
        CHECK(len == n);
        CHECK(back == ((cp >= 0xD800 && cp <= 0xDFFF) ? UTF8_BAD : cp));
    }
}

static void test_moves(void)
{
    const char *s = "a\xC3\xA9\xE2\x82\xAC"
                    "b"; /* a é € b: bytes 0, 1-2, 3-5, 6 */
    CHECK_EQ(utf8_next(s, 0, -1), 1);
    CHECK_EQ(utf8_next(s, 1, -1), 3);
    CHECK_EQ(utf8_next(s, 3, -1), 6);
    CHECK_EQ(utf8_next(s, 3, 5), 4); /* cut short by n: one bad byte */
    CHECK_EQ(utf8_prev(s, 7), 6);
    CHECK_EQ(utf8_prev(s, 6), 3);
    CHECK_EQ(utf8_prev(s, 3), 1);
    CHECK_EQ(utf8_prev(s, 1), 0);
    CHECK_EQ(utf8_prev(s, 0), 0);
    CHECK_EQ(utf8_prev("\x80\x80", 2), 1); /* stray continuation bytes go one at a time */

    CHECK_EQ(utf8_clip(s, 7), 7);
    CHECK_EQ(utf8_clip(s, 6), 6);
    CHECK_EQ(utf8_clip(s, 5), 3); /* inside € */
    CHECK_EQ(utf8_clip(s, 4), 3);
    CHECK_EQ(utf8_clip(s, 3), 3);
    CHECK_EQ(utf8_clip(s, 2), 1); /* inside é */
    CHECK_EQ(utf8_clip(s, 1), 1);
    CHECK_EQ(utf8_clip(s, 0), 0);
    CHECK_EQ(utf8_clip("\x80\x80\x80\x80\x80", 5), 5); /* bad text is kept as it is */

    CHECK_EQ(utf8_count(s, -1), 4);
    CHECK_EQ(utf8_count(s, 3), 2);
    CHECK_EQ(utf8_count("\xC3", -1), 1);
}

static void test_fonts(void)
{
    const ui_font_t *f = &ui_font_std;
    CHECK(ui_font_has(f, 'A'));
    CHECK(ui_font_has(f, 0xFFFD));       /* every font has the box */
    CHECK_EQ(ui_char_base(0xE9), 'e');   /* é */
    CHECK_EQ(ui_char_base(0x1EDD), 'o'); /* ờ: two accents */
    CHECK_EQ(ui_char_base(0x142), 'l');  /* ł: not a decomposition */
    CHECK_EQ(ui_char_base(0x201C), '"'); /* curly quote */
    CHECK_EQ(ui_char_base('A'), 'A');
    CHECK_EQ(ui_char_base(0x4E2D), 0x4E2D); /* a Chinese character has no base */

    /* A character the font lacks draws as its base letter, else the box. */
    if (!ui_font_has(f, 0xE9)) {
        CHECK(ui_font_glyph(f, 0xE9) == ui_font_glyph(f, 'e'));
    }
    CHECK(ui_font_glyph(f, 0x4E2D) == ui_font_glyph(f, 0xFFFD));
    CHECK(ui_font_glyph(f, 0x301) == NULL || ui_font_has(f, 0x301)); /* lone accent */

    /* Text functions count characters, not bytes, and never cut one. */
    if (!ui_font_has(f, 0xE9)) {
        CHECK_EQ(ui_text_width(f, "\xC3\xA9"), ui_text_width(f, "e"));
    }
    if (!ui_font_has(f, 0x301)) { /* e + a combining acute the font lacks: just the e */
        CHECK_EQ(ui_text_width(f, "e\xCC\x81"), ui_text_width(f, "e"));
    }
    const char *word = "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"; /* éééé */
    for (int w = 0; w < 60; w++) {
        int n = ui_text_fit(f, word, w);
        CHECK(n % 2 == 0); /* always whole characters */
    }
    CHECK_EQ(ui_text_fit(f, word, 1000), 8);
    CHECK_EQ(ui_text_fit(f, "\xFF\xFF", 1000), 2); /* bad bytes are characters too */
}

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

static void test_wrap(void)
{
    /* One long word of 2-byte characters breaks between characters. */
    const char *word = "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9";
    int w = ui_text_width(&ui_font_std, "\xC3\xA9\xC3\xA9");
    s_nlines = 0;
    ui_text_wrap(&ui_font_std, word, w, collect, NULL);
    CHECK_EQ(s_nlines, 3);
    for (int i = 0; i < 3 && i < s_nlines; i++) {
        CHECK_EQ(strlen(s_lines[i]), 4);
    }
    /* Narrower than one character: still one whole character a line. */
    s_nlines = 0;
    ui_text_wrap(&ui_font_std, "\xC3\xA9\xC3\xA9", 1, collect, NULL);
    CHECK_EQ(s_nlines, 2);
    CHECK(!strcmp(s_lines[0], "\xC3\xA9"));
}

int main(void)
{
    ui_fb_init();
    test_decode();
    test_encode();
    test_moves();
    test_fonts();
    test_wrap();
    TEST_MAIN_END();
}
