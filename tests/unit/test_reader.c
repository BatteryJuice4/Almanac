/* test_reader.c — Reader's line layout (apps/reader/reader_text.h): UTF-8 kept where the fonts draw it,
 * word wrap with exact byte offsets, Markdown headings, long words, partial windows. */
#include <string.h>

#include "apps/reader/reader_text.h"
#include "test.h"

static const char *ascii(const char *s)
{
    static char out[64];
    int used;
    snprintf(out, sizeof(out), "%s", rt_char(s, (int)strlen(s), &used));
    return out;
}

static void test_chars(void)
{
    int used;
    CHECK(!strcmp(rt_char("A", 1, &used), "A") && used == 1);
    CHECK(!strcmp(ascii("\xe2\x80\x9c"), "\xe2\x80\x9c")); /* curly quotes kept */
    CHECK(!strcmp(ascii("\xe2\x80\x94"), "\xe2\x80\x94") && !strcmp(ascii("\xe2\x80\xa6"), "\xe2\x80\xa6"));
    CHECK(!strcmp(ascii("\xc3\xa9"), "\xc3\xa9") && !strcmp(ascii("\xc3\x91"), "\xc3\x91"));
    CHECK(!strcmp(rt_char("\xe2\x80\xa6x", 4, &used), "\xe2\x80\xa6") && used == 3);
    CHECK(!strcmp(ascii("\xc8\x9b"), "\xc8\x9b"));   /* ț */
    CHECK(!strcmp(ascii("\xf0\x9f\x98\x80"), "?")); /* an emoji */
    CHECK(!strcmp(ascii("\xef\xbb\xbf"), "")); /* byte order mark */
    CHECK(!strcmp(ascii("\xe4\xb8\xad"), "?")); /* a CJK character */
    CHECK(!strcmp(rt_char("\xc3", 1, &used), "?") && used == 1); /* cut short */
    CHECK(!strcmp(ascii("\t"), " "));
}

static void test_wrap(void)
{
    const char *t = "The quick brown fox jumps over the lazy dog again and again.\nNext";
    int n = (int)strlen(t);
    rt_line_t l;
    int w = ui_text_width(&ui_font_std, "The quick brown fox");
    CHECK(rt_line(&ui_font_std, &ui_font_bold, t, n, 0, true, false, false, w, &l));
    CHECK(l.start == 0 && l.len == 19 && l.next == 20 && !l.bold); /* "The quick brown fox" */
    int pos = l.next, lines = 1;
    while (rt_line(&ui_font_std, &ui_font_bold, t, n, pos, false, false, false, w, &l)) {
        lines++;
        CHECK(l.next > pos);
        if (t[l.next - 1] == '\n') {
            CHECK(!strncmp(t + l.next, "Next", 4));
        }
        pos = l.next;
    }
    CHECK(pos == n && lines >= 4);
    /* A word longer than the line is broken. */
    const char *longw = "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz";
    CHECK(rt_line(&ui_font_std, &ui_font_bold, longw, 52, 0, true, false, false, 60, &l));
    CHECK(l.len > 0 && l.len < 52 && l.next == l.len);
    /* UTF-8: offsets stay raw bytes. */
    const char *u = "caf\xc3\xa9 \xe2\x80\x9chi\xe2\x80\x9d\n";
    CHECK(rt_line(&ui_font_std, &ui_font_bold, u, (int)strlen(u), 0, true, false, false, 200, &l));
    CHECK(l.len == (int)strlen(u) - 1 && l.next == (int)strlen(u));
}

/* Emphasis marks (Markdown and converted books): hidden, carried across a wrap, reset at a
 * paragraph; "* * *", snake_case and escaped marks stay text. */
static void test_marks(void)
{
    rt_line_t l;
    const char *t = "a _b c_ d **e**\n";
    int n = (int)strlen(t);
    CHECK(rt_line_marks(&ui_font_std, &ui_font_bold, t, n, 0, true, false, 0, false, 200, &l));
    CHECK(l.emph == 0 && l.emph_next == 0 && l.len == n - 1);
    /* the plain width of "a b c d e" fits: the marks take no room */
    int w = ui_text_width(&ui_font_std, "a b c d ") + ui_text_width(&ui_font_bold, "e") + 2;
    CHECK(rt_line_marks(&ui_font_std, &ui_font_bold, t, n, 0, true, false, 0, false, w, &l));
    CHECK(l.next == n);
    /* italic open across a wrap */
    const char *u = "_one two three_ four\nnext";
    int un = (int)strlen(u);
    int uw = ui_text_width(&ui_font_std, "one two");
    CHECK(rt_line_marks(&ui_font_std, &ui_font_bold, u, un, 0, true, false, 0, false, uw, &l));
    CHECK(l.emph == 0 && l.emph_next == RT_EM_ITAL && !strncmp(u + l.next, "three", 5));
    int p = l.next;
    CHECK(rt_line_marks(&ui_font_std, &ui_font_bold, u, un, p, false, false, l.emph_next, false, 200, &l));
    CHECK(l.emph == RT_EM_ITAL && l.emph_next == 0);
    /* a wrap just before an opening mark: the next line starts inside it */
    const char *x = "is a _promise_ ok\n";
    CHECK(rt_line_marks(&ui_font_std, &ui_font_bold, x, (int)strlen(x), 0, true, false, 0, false,
                        ui_text_width(&ui_font_std, "is a pro"), &l));
    CHECK(!strncmp(x + l.next, "promise", 7) && l.emph_next == RT_EM_ITAL);
    /* a new paragraph starts plain */
    CHECK(rt_line_marks(&ui_font_std, &ui_font_bold, u, un, l.next, true, false, RT_EM_ITAL, false, 200, &l));
    CHECK(l.emph == 0);
    /* left as text: a rule, snake_case, an escaped mark, a lone star */
    const char *v = "* * * snake_case \\*x\\* 2 * 3\n";
    CHECK(rt_line_marks(&ui_font_std, &ui_font_bold, v, (int)strlen(v), 0, true, false, 0, false, 400, &l));
    CHECK(l.emph_next == 0);
    /* .txt: nothing read */
    CHECK(rt_line(&ui_font_std, &ui_font_bold, u, un, 0, true, false, false, 400, &l));
    CHECK(l.emph == RT_PLAIN && l.emph_next == RT_PLAIN);
}

static void test_heading(void)
{
    const char *t = "## Chapter One\nText";
    rt_line_t l;
    CHECK(rt_line(&ui_font_std, &ui_font_bold, t, (int)strlen(t), 0, true, false, false, 200, &l));
    CHECK(l.bold && l.start == 3 && l.len == 11 && l.next == 15);
    CHECK(rt_line(&ui_font_std, &ui_font_bold, t, (int)strlen(t), 15, true, true, false, 200, &l));
    CHECK(!l.bold);
    /* Mid-paragraph "#" is text. */
    CHECK(rt_line(&ui_font_std, &ui_font_bold, "a #b", 4, 2, false, false, false, 200, &l));
    CHECK(!l.bold && l.start == 2);
}

static void test_partial(void)
{
    /* No line break in the window and the file goes on: ask for more. */
    const char *t = "short words only";
    rt_line_t l;
    CHECK(!rt_line(&ui_font_std, &ui_font_bold, t, (int)strlen(t), 0, true, false, true, 300, &l));
    CHECK(rt_line(&ui_font_std, &ui_font_bold, t, (int)strlen(t), 0, true, false, false, 300, &l));
    CHECK(!rt_line(&ui_font_std, &ui_font_bold, t, (int)strlen(t), (int)strlen(t), true, false,
                   false, 300, &l));
}

int main(void)
{
    test_chars();
    test_wrap();
    test_heading();
    test_marks();
    test_partial();
    TEST_MAIN_END();
}
