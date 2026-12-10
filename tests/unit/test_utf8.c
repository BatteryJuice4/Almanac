/* test_utf8.c — UTF-8 helpers (ui/utf8.c) and how fonts draw characters (ui/font.c). */
#include <string.h>

#include "test.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/accent.h"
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

static void test_case(void)
{
    CHECK_EQ(utf8_lower('A'), 'a');
    CHECK_EQ(utf8_upper('z'), 'Z');
    CHECK_EQ(utf8_lower('1'), '1');
    CHECK_EQ(utf8_lower(0xC9), 0xE9);   /* É é */
    CHECK_EQ(utf8_upper(0xE9), 0xC9);
    CHECK_EQ(utf8_upper(0xF7), 0xF7);   /* ÷ */
    CHECK_EQ(utf8_lower(0xD7), 0xD7);   /* × */
    CHECK_EQ(utf8_upper(0xDF), 0xDF);   /* ß has no single capital */
    CHECK_EQ(utf8_upper(0xFF), 0x178);  /* ÿ Ÿ */
    CHECK_EQ(utf8_lower(0x178), 0xFF);
    CHECK_EQ(utf8_lower(0x141), 0x142); /* Ł ł (odd capitals) */
    CHECK_EQ(utf8_upper(0x142), 0x141);
    CHECK_EQ(utf8_lower(0x104), 0x105); /* Ą ą (even capitals) */
    CHECK_EQ(utf8_upper(0x17E), 0x17D); /* ž Ž */
    CHECK_EQ(utf8_lower(0x130), 'i');   /* İ: the general rule */
    CHECK_EQ(utf8_upper(0x131), 'I');   /* ı */
    CHECK_EQ(utf8_upper(0x219), 0x218); /* ș Ș */
    CHECK_EQ(utf8_lower(0x152), 0x153); /* Œ œ */
    CHECK_EQ(utf8_lower(0x391), 0x3B1); /* Α α */
    CHECK_EQ(utf8_upper(0x3C2), 0x3A3); /* final ς: Σ */
    CHECK_EQ(utf8_lower(0x3A3), 0x3C3);
    CHECK_EQ(utf8_lower(0x386), 0x3AC); /* Ά ά */
    CHECK_EQ(utf8_lower(0x410), 0x430); /* А а */
    CHECK_EQ(utf8_upper(0x451), 0x401); /* ё Ё */
    CHECK_EQ(utf8_upper(0x491), 0x490); /* ґ Ґ */
    CHECK_EQ(utf8_lower(0x2014), 0x2014);
    CHECK(utf8_is_letter(0xE9) && utf8_is_letter(0x3C9) && utf8_is_letter(0x44F));
    CHECK(!utf8_is_letter(0xD7) && !utf8_is_letter(0x2019) && !utf8_is_letter('3'));
}

static void test_accents(void)
{
    CHECK_EQ(ui_accent_add('e', UI_ACC_ACUTE), 0xE9);
    CHECK_EQ(ui_accent_add('E', UI_ACC_GRAVE), 0xC8);
    CHECK_EQ(ui_accent_add('s', UI_ACC_CARON), 0x161);
    CHECK_EQ(ui_accent_add('Z', UI_ACC_CARON), 0x17D);
    CHECK_EQ(ui_accent_add('y', UI_ACC_DIAERESIS), 0xFF);
    CHECK_EQ(ui_accent_add('Y', UI_ACC_DIAERESIS), 0x178);
    CHECK_EQ(ui_accent_add('x', UI_ACC_ACUTE), 0);
    CHECK_EQ(ui_accent_add(0x3B5, UI_ACC_ACUTE), 0x3AD);     /* ε: έ (tonos) */
    CHECK_EQ(ui_accent_add(0x3A9, UI_ACC_ACUTE), 0x38F);     /* Ω: Ώ */
    CHECK_EQ(ui_accent_add(0x3C5, UI_ACC_DIAERESIS), 0x3CB); /* υ: ϋ */
    CHECK_EQ(ui_accent_add(0x415, UI_ACC_DIAERESIS), 0x401); /* Е: Ё */
    CHECK_EQ(ui_accent_add(0x456, UI_ACC_DIAERESIS), 0x457); /* і: ї */
    CHECK_EQ(ui_accent_add(0x433, UI_ACC_ACUTE), 0x453);     /* г: ѓ */
    CHECK_EQ(ui_accent_add('e', (ui_accent_t)99), 0);
    uint16_t f[16];
    int n = ui_accent_forms('e', f, 16);
    CHECK(n >= 9);
    CHECK_EQ(f[0], 0xE8); /* è é ê ë ē ĕ ė ę ě */
    CHECK_EQ(f[1], 0xE9);
    n = ui_accent_forms('A', f, 16);
    CHECK(n >= 9 && f[0] == 0xC0 && f[n - 1] == 0xC6); /* À ... Æ */
    n = ui_accent_forms('I', f, 16);
    for (int i = 0; i < n; i++) {
        CHECK(f[i] != 'I'); /* ı's capital is plain I: left out */
    }
    CHECK_EQ(ui_accent_forms('1', f, 16), 0);
    CHECK_EQ(ui_accent_forms('o', f, 3), 3);
    n = ui_accent_forms(0x3B9, f, 16); /* ι: ί ϊ (the fonts have no ΐ) */
    CHECK(n == 2 && f[0] == 0x3AF && f[1] == 0x3CA);
    n = ui_accent_forms(0x3A3, f, 16); /* Σ: ς's capital is Σ itself, left out */
    CHECK_EQ(n, 0);
    n = ui_accent_forms(0x438, f, 16); /* и: the other languages' letters first */
    CHECK(n >= 3 && f[0] == 0x456 && f[1] == 0x457 && f[2] == 0x439);
    n = ui_accent_forms(0x414, f, 16); /* Д: Ђ Џ */
    CHECK(n == 2 && f[0] == 0x402 && f[1] == 0x40F);
}

int main(void)
{
    ui_fb_init();
    test_case();
    test_accents();
    test_decode();
    test_encode();
    test_moves();
    test_fonts();
    test_wrap();
    TEST_MAIN_END();
}
