/* Romaji typed letter by letter (ui/kana.h), and where Japanese lines break (ui/font_ja.h). */
#include <string.h>

#include "test.h"
#include "ui/font_ja.h"
#include "ui/kana.h"
#include "ui/utf8.h"

static char s_buf[256];

/* Types s as a field would; returns the text. */
static const char *type(const char *s, bool kata)
{
    int n = 0, pend = 0;
    s_buf[0] = '\0';
    for (; *s; s++) {
        char out[KANA_OUT];
        int start = n - pend, rest;
        uint32_t before =
            start ? utf8_decode(s_buf + utf8_prev(s_buf, start), -1, NULL) : 0;
        int k = ui_kana_type(s_buf + start, pend, before, (uint8_t)*s, kata, out, &rest);
        memcpy(s_buf + start, out, (size_t)k + 1);
        n = start + k;
        pend = rest;
    }
    return s_buf;
}

#define IS(in, want) CHECK(!strcmp(type(in, false), want))

int main(void)
{
    IS("konnichiha", "こんいちは"); /* nn is ん by itself, as everywhere */
    IS("konnnichiha", "こんにちは");
    IS("toukyou", "とうきょう");
    IS("shinbun", "しんぶn"); /* the last n is waiting */
    IS("shinbun ", "しんぶん ");
    IS("gakkou", "がっこう");
    IS("matcha", "まっちゃ");
    IS("kin'youbi", "きんようび");
    IS("hon ", "ほん ");
    IS("hon.", "ほん。");
    IS("ra-men,", "らーめん、");
    IS("[hai]", "「はい」");
    IS("3.5", "3.5");
    IS("2026-12", "2026-12");
    IS("k", "k"); /* waiting */
    IS("sh", "sh");
    IS("qa", "qあ"); /* not a syllable */
    IS("Pdesu", "Pです"); /* capitals stay */
    IS("xtu", "っ");
    CHECK(!strcmp(type("ko-hi-", true), "コーヒー"));
    CHECK(!strcmp(type("paathi-", true), "パアティー"));

    CHECK(ui_kana_mark(0x306F) == 0x3070 && ui_kana_mark(0x3070) == 0x3071); /* は ば ぱ */
    CHECK(ui_kana_mark(0x3071) == 0x306F);
    CHECK(ui_kana_mark(0x3064) == 0x3063 && ui_kana_mark(0x3063) == 0x3065); /* つ っ づ */
    CHECK(ui_kana_mark(0x30AB) == 0x30AC && ui_kana_mark(0x30A6) == 0x30A5); /* カ ガ, ウ ゥ */
    CHECK(ui_kana_mark(0x306A) == 0x306A && ui_kana_mark('a') == 'a' && ui_kana_mark(0x65E5) == 0x65E5);
    for (uint32_t c = 0x3041; c <= 0x30FC; c++) { /* every circle closes */
        uint32_t m = ui_kana_mark(c);
        for (int i = 0; i < 4 && m != c; i++) {
            m = ui_kana_mark(m);
        }
        CHECK(m == c);
    }

    CHECK(ui_break_between(0x65E5, 0x672C));  /* 日|本 */
    CHECK(!ui_break_between(0x672C, 0x3002)); /* 本。 */
    CHECK(!ui_break_between(0x300C, 0x672C)); /* 「本 */
    CHECK(!ui_break_between(0x304D, 0x3087)); /* きょ */
    CHECK(!ui_break_between('a', 'b'));
    CHECK(ui_break_between('a', 0x672C));
    /* Without the file: boxes, no crash. */
    CHECK(ui_ja_glyph(&ui_font_std, 0x672C) == NULL);
    CHECK(!ui_ja_set((const uint8_t *)"JAF1", 4));
    TEST_MAIN_END();
}
