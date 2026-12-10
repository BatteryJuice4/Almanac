/* test_vt.c — the terminal emulator (os/vt.c). */

#include <stdlib.h>
#include <string.h>

#include "os/vt.h"
#include "test.h"

#define CHECK_STR(a, b)                                                                            \
    do {                                                                                           \
        const char *sa_ = (a), *sb_ = (b);                                                         \
        if (strcmp(sa_, sb_)) {                                                                    \
            fprintf(stderr, "%s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, sa_, sb_);            \
            g_test_failures++;                                                                     \
        }                                                                                          \
    } while (0)

#define MAXC 80
#define MAXR 26
#define SB   50

static vt_t vt;
static void *mem;
static char replies[128];

static void on_reply(void *ctx, const char *s, int n)
{
    (void)ctx;
    strncat(replies, s, (size_t)n);
}

static void fresh(int cols, int rows)
{
    vt_init(&vt, mem, MAXC, MAXR, SB, cols, rows);
    vt.reply = on_reply;
    replies[0] = 0;
}

static const char *row(int y)
{
    static char buf[MAXC + 1];
    vt_row_text(&vt, y, buf, sizeof(buf));
    return buf;
}

static void test_text_and_wrap(void)
{
    fresh(10, 4);
    vt_puts(&vt, "hello\r\nworld");
    CHECK_STR(row(0), "hello");
    CHECK_STR(row(1), "world");
    CHECK_EQ(vt.x, 5);
    CHECK_EQ(vt.y, 1);
    /* the last column waits for the next character before wrapping */
    fresh(10, 4);
    vt_puts(&vt, "0123456789");
    CHECK_EQ(vt.y, 0);
    CHECK_EQ(vt.x, 9);
    CHECK(vt.wrap_next);
    vt_puts(&vt, "\r\n");
    CHECK_EQ(vt.y, 1); /* no blank line from the pending wrap */
    vt_puts(&vt, "0123456789A");
    CHECK_STR(row(2), "A");
    /* no autowrap: the last column is overwritten */
    fresh(10, 4);
    vt_puts(&vt, "\033[?7l0123456789XY");
    CHECK_STR(row(0), "012345678Y");
    /* tabs every 8; BS */
    fresh(20, 4);
    vt_puts(&vt, "a\tb\tc\bd");
    CHECK_STR(row(0), "a       b       d"); /* BS onto the c */
}

static void test_scroll_and_scrollback(void)
{
    fresh(10, 3);
    vt_puts(&vt, "1\r\n2\r\n3\r\n4\r\n5");
    CHECK_STR(row(0), "3");
    CHECK_STR(row(2), "5");
    CHECK_EQ(vt.sb_count, 2);
    char t[16];
    const vt_cell_t *l = vt_line(&vt, 0, 2); /* two lines back: "1" at the top */
    CHECK_EQ(l[0].ch, '1');
    l = vt_line(&vt, 2, 2);
    CHECK_EQ(l[0].ch, '3');
    (void)t;
    /* the ring keeps the last SB lines */
    fresh(10, 3);
    for (int i = 0; i < SB + 10; i++)
        vt_puts(&vt, "x\r\n");
    CHECK_EQ(vt.sb_count, SB);
    /* a scroll region: lines leaving it are not kept */
    fresh(10, 5);
    vt_puts(&vt, "top\033[2;4r\033[4;1Ha\r\nb\r\nc");
    CHECK_STR(row(0), "top");
    CHECK_STR(row(1), "a");
    CHECK_STR(row(2), "b");
    CHECK_STR(row(3), "c");
    CHECK_EQ(vt.sb_count, 0);
    /* reverse index at the top of the region scrolls it down */
    vt_puts(&vt, "\033[2;1H\033MZ");
    CHECK_STR(row(1), "Z");
    CHECK_STR(row(2), "a");
    CHECK_STR(row(0), "top");
}

static void test_cursor_and_erase(void)
{
    fresh(10, 4);
    vt_puts(&vt, "abcdefghij\r\nklmnopqrst");
    vt_puts(&vt, "\033[1;3H\033[K");
    CHECK_STR(row(0), "ab");
    vt_puts(&vt, "\033[2;5H\033[1K");
    CHECK_STR(row(1), "     pqrst");
    vt_puts(&vt, "\033[2J");
    CHECK_STR(row(1), "");
    /* moves are clamped; CUP is 1-based */
    vt_puts(&vt, "\033[99;99HX");
    CHECK_EQ(vt.y, 3);
    CHECK_STR(row(3), "         X");
    vt_puts(&vt, "\033[H\033[3C\033[2BY\033[AZ");
    CHECK_STR(row(2), "   Y");
    CHECK_STR(row(1), "    Z");
    /* insert / delete characters and lines */
    fresh(10, 4);
    vt_puts(&vt, "abcdef\033[1;3H\033[2@");
    CHECK_STR(row(0), "ab  cdef");
    vt_puts(&vt, "\033[3P");
    CHECK_STR(row(0), "abdef");
    vt_puts(&vt, "\r\n1\r\n2\r\n3\033[2;1H\033[L");
    CHECK_STR(row(1), "");
    CHECK_STR(row(2), "1");
    CHECK_STR(row(3), "2");
    vt_puts(&vt, "\033[2M");
    CHECK_STR(row(1), "2");
    CHECK_STR(row(2), "");
    CHECK_EQ(vt.sb_count, 0);
    /* save / restore */
    vt_puts(&vt, "\033[3;4H\0337\033[H\0338Q");
    CHECK_STR(row(2), "   Q");
    /* erase characters */
    fresh(10, 2);
    vt_puts(&vt, "abcdef\033[1;2H\033[3X");
    CHECK_STR(row(0), "a   ef");
}

static void test_attributes(void)
{
    fresh(10, 2);
    vt_puts(&vt, "\033[1;4;7;31;42mA\033[0mB\033[94mC\033[38;5;196mD\033[38;2;0;0;255mE");
    const vt_cell_t *r = vt_line(&vt, 0, 0);
    CHECK_EQ(r[0].attr, VT_A_BOLD | VT_A_UNDER | VT_A_REVERSE);
    CHECK_EQ(VT_FG(r[0].color), 1);
    CHECK_EQ(VT_BG(r[0].color), 2);
    CHECK_EQ(r[1].attr, 0);
    CHECK_EQ(r[1].color, VT_COLOR(VT_C_DEFAULT, VT_C_DEFAULT));
    CHECK_EQ(VT_FG(r[2].color), 4);
    CHECK(r[2].attr & VT_A_BOLD);
    CHECK_EQ(VT_FG(r[3].color), 1); /* 196 = bright red */
    CHECK_EQ(VT_FG(r[4].color), 4);
    /* faint, and 22 ending both faint and bold */
    fresh(10, 2);
    vt_puts(&vt, "\033[2mA\033[1mB\033[22mC");
    r = vt_line(&vt, 0, 0);
    CHECK_EQ(r[0].attr, VT_A_DIM);
    CHECK_EQ(r[1].attr, VT_A_DIM | VT_A_BOLD);
    CHECK_EQ(r[2].attr, 0);
    /* erasing takes the background colour */
    fresh(10, 2);
    vt_puts(&vt, "\033[44m\033[2J");
    CHECK_EQ(VT_BG(vt_line(&vt, 1, 0)[5].color), 4);
}

static void test_alt_screen_and_modes(void)
{
    fresh(10, 3);
    vt_puts(&vt, "shell\r\n$ ");
    vt_puts(&vt, "\033[?1049h\033[Hfull");
    CHECK(vt.on_alt);
    CHECK_STR(row(0), "full");
    vt_puts(&vt, "\033[?1049l");
    CHECK(!vt.on_alt);
    CHECK_STR(row(0), "shell");
    CHECK_EQ(vt.x, 2);
    CHECK_EQ(vt.y, 1);
    /* cursor keys */
    char k[8];
    CHECK_EQ(vt_key(&vt, VT_KEY_UP, k), 3);
    CHECK(!memcmp(k, "\033[A", 3));
    vt_puts(&vt, "\033[?1h");
    vt_key(&vt, VT_KEY_LEFT, k);
    CHECK(!memcmp(k, "\033OD", 3));
    CHECK_EQ(vt_key(&vt, '\n', k), 1);
    CHECK_EQ(k[0], '\r');
    CHECK_EQ(vt_key(&vt, '\b', k), 1);
    CHECK_EQ(k[0], 0x7F);
    CHECK_EQ(vt_key(&vt, VT_KEY_PGDN, k), 4);
    /* cursor visibility; insert mode */
    vt_puts(&vt, "\033[?25l");
    CHECK(!vt.cursor_on);
    fresh(10, 2);
    vt_puts(&vt, "abc\033[1;1H\033[4hX");
    CHECK_STR(row(0), "Xabc");
}

static void test_replies_and_strings(void)
{
    fresh(10, 4);
    vt_puts(&vt, "\033[2;3H\033[6n");
    CHECK_STR(replies, "\033[2;3R");
    replies[0] = 0;
    vt_puts(&vt, "\033[c\033[5n");
    CHECK_STR(replies, "\033[?1;2c\033[0n");
    /* OSC title, with BEL or ST */
    vt_puts(&vt, "\033]0;user@host: ~\007");
    CHECK_STR(vt.title, "user@host: ~");
    vt_puts(&vt, "\033]2;other\033\\x");
    CHECK_STR(vt.title, "other");
    CHECK_EQ(vt_line(&vt, 1, 0)[2].ch, 'x');
    /* DCS skipped; unknown CSI ignored; BEL counted */
    fresh(10, 2);
    vt_puts(&vt, "\033P1$r0m\033\\a\033[?2004hb\033[>4;1mc\007");
    CHECK_STR(row(0), "abc");
    CHECK_EQ(vt.bells, 1);
}

static void test_unicode_and_lines(void)
{
    fresh(20, 3);
    vt_puts(&vt, "\xe2\x94\x8c\xe2\x94\x80\xe2\x94\x90 caf\xc3\xa9 \xe2\x80\x9cq\xe2\x80\x9d");
    const vt_cell_t *r = vt_line(&vt, 0, 0);
    CHECK_EQ(r[0].ch, VT_CH_LINE | VT_LINE_D | VT_LINE_R);
    CHECK_EQ(r[1].ch, VT_CH_LINE | VT_LINE_L | VT_LINE_R);
    CHECK_STR(row(0), "+-+ caf\xc3\xa9 \xe2\x80\x9cq\xe2\x80\x9d"); /* letters kept */
    CHECK_EQ(r[7].ch, 0xE9);
    /* a wide character takes two cells; combining marks none */
    fresh(20, 3);
    vt_puts(&vt, "\xe4\xb8\xad|e\xcc\x81|");
    CHECK_STR(row(0), "? |e|");
    /* DEC line drawing */
    fresh(20, 3);
    vt_puts(&vt, "\033(0lqk\033(Bq");
    CHECK_STR(row(0), "+-+q");
    /* a broken sequence shows '?' and goes on */
    fresh(20, 3);
    vt_puts(&vt, "a\xc3z\xff");
    CHECK_STR(row(0), "a?z?");
}

static void test_resize(void)
{
    fresh(20, 5);
    vt_puts(&vt, "1\r\n2\r\n3\r\n4\r\n5");
    vt_resize(&vt, 10, 3);
    CHECK_EQ(vt.rows, 3);
    CHECK_STR(row(0), "3");
    CHECK_STR(row(2), "5");
    CHECK_EQ(vt.y, 2);
    CHECK_EQ(vt.sb_count, 2);
    vt_resize(&vt, 60, 6);
    CHECK_EQ(vt.cols, 60);
    CHECK_STR(row(0), "3");
    CHECK_STR(row(5), "");
    vt_puts(&vt, "\033[1;60HZ");
    CHECK_EQ(vt_line(&vt, 0, 0)[59].ch, 'Z');
    /* ESC c resets */
    vt_puts(&vt, "\033[?25l\033c");
    CHECK(vt.cursor_on);
    CHECK_STR(row(0), "");
}

int main(void)
{
    mem = malloc(vt_mem_size(MAXC, MAXR, SB));
    test_text_and_wrap();
    test_scroll_and_scrollback();
    test_cursor_and_erase();
    test_attributes();
    test_alt_screen_and_modes();
    test_replies_and_strings();
    test_unicode_and_lines();
    test_resize();
    free(mem);
    TEST_MAIN_END();
}
