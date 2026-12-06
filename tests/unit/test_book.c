/* test_book.c — Reader's EPUB and HTML books (apps/reader/reader_book.h) on top of
 * os/zip.c and os/inflate.c: the test books of tests/ui/epub/ (make_books.py) converted to
 * text, their chapters and titles, a protected book, a non-book, the contents file, and
 * the inflater fed damaged data (it must fail cleanly, never crash). */
#include <string.h>

#include "apps/reader/reader_book.h"
#include "os/fs.h"
#include "os/zip.h"
#include "test.h"
#include "test_data.h"

#define HAS(text, s) CHECK(strstr((text), (s)) != NULL)
#define LACKS(text, s) CHECK(strstr((text), (s)) == NULL)

static uint8_t g_work[RB_WORK_SIZE];
static char g_text[64 * 1024];
static rb_toc_t g_toc;

/* Copies a test book from the repository onto the simulated card. */
static void put_book(const char *name)
{
    char host[512], path[HAL_FS_PATH_MAX];
    snprintf(host, sizeof(host), "%s/tests/ui/epub/%s", PDA_TEST_ROOT, name);
    FILE *f = fopen(host, "rb");
    CHECK(f != NULL);
    if (!f)
        return;
    static char buf[64 * 1024];
    int n = (int)fread(buf, 1, sizeof(buf), f);
    fclose(f);
    snprintf(path, sizeof(path), "/sd/%s", name);
    CHECK_EQ(fs_write_file(path, buf, n), 0);
}

static int convert(const char *name)
{
    char src[HAL_FS_PATH_MAX], dst[HAL_FS_PATH_MAX];
    snprintf(src, sizeof(src), "/sd/%s", name);
    snprintf(dst, sizeof(dst), "/sd/text/%s.txt", name); /* kept, to look at */
    fs_mkdirs("/sd/text");
    g_text[0] = '\0';
    int rc = rb_convert(src, dst, &g_toc, g_work, sizeof(g_work));
    if (rc == RB_OK) {
        int n = fs_read_file(dst, g_text, sizeof(g_text) - 1);
        g_text[n > 0 ? n : 0] = '\0';
    }
    return rc;
}

static const char *at(int ch)
{
    return g_text + g_toc.ch[ch].at;
}

static void test_epub2(void)
{
    put_book("The Clockmaker.epub");
    CHECK_EQ(convert("The Clockmaker.epub"), RB_OK);
    CHECK(!strcmp(g_toc.title, "The Clockmaker's Daughter"));
    CHECK(!strncmp(g_text, "# One: The Shop on Mill Lane\n\nAda\xe2\x80\x99s father mended clocks & watches in a", 60));
    HAS(g_text, "\xe2\x80\x9c" "Every clock,\xe2\x80\x9d he said,");
    HAS(g_text, "The shop sold three things:\n\n- clocks that ran fast,\n- clocks that ran slow,\n- and one that stood still\xe2\x80\x94on purpose.\n\n* * *\n\n# Two: Winding Day\n\n");
    HAS(g_text, "was wound,\none by one, from the left.");
    LACKS(g_text, "never shown");
    LACKS(g_text, "markup");
    LACKS(g_text, "Cover");
    HAS(g_text, "Tick 259: the long hall");
    CHECK(strlen(g_text) > 32768); /* the long chapter came through the window whole */
    CHECK(strstr(g_text, "\n\n\n") == NULL);
    CHECK_EQ(g_toc.nch, 3);
    CHECK(!strcmp(g_toc.ch[0].name, "One: The Shop on Mill Lane") && g_toc.ch[0].at == 0);
    CHECK(!strcmp(g_toc.ch[1].name, "Two: Winding Day") && !strncmp(at(1), "# Two: Winding", 14));
    CHECK(!strcmp(g_toc.ch[2].name, "Three: The Hall of Clocks") &&
          !strncmp(at(2), "# Three: The Hall", 17));
}

static void test_epub3(void)
{
    put_book("Small Hours.epub");
    CHECK_EQ(convert("Small Hours.epub"), RB_OK);
    CHECK(!strcmp(g_toc.title, "Small Hours"));
    CHECK(!strncmp(g_text, "Midnight\n\nThe town slept.", 25));
    HAS(g_text, "He packed by candlelight.\n\nBefore Dawn\n\nAt five the sky");
    HAS(g_text, "the colour of milk.\n\n  a list:\n    bread\n    a map\n");
    CHECK_EQ(g_toc.nch, 2); /* the landmarks nav is not the contents */
    CHECK(!strcmp(g_toc.ch[0].name, "Midnight") && g_toc.ch[0].at == 0);
    CHECK(!strcmp(g_toc.ch[1].name, "Before Dawn") && !strncmp(at(1), "Before Dawn\n", 12));
}

static void test_html(void)
{
    put_book("Field Notes.html");
    CHECK_EQ(convert("Field Notes.html"), RB_OK);
    CHECK(!strncmp(g_text, "# Field Notes\n\nNotes from a week", 32));
    HAS(g_text, "three herons \xe2\x80\x94 or the same heron");
    HAS(g_text, "Miles 11\n\nBlisters 2\n\nCaf\xc3\xa9 at the harbour");
    CHECK_EQ(g_toc.nch, 3); /* every heading of the page */
    CHECK(!strcmp(g_toc.ch[1].name, "Monday") && !strncmp(at(1), "# Monday", 8));
    CHECK(!strcmp(g_toc.ch[2].name, "Tuesday") && !strncmp(at(2), "# Tuesday", 9));
}

static void test_errors(void)
{
    put_book("Locked.epub");
    fs_mkdirs("/sd/text");
    fs_write_file("/sd/text/Locked.epub.txt", "old", 3);
    CHECK_EQ(convert("Locked.epub"), RB_EDRM);
    CHECK_EQ(fs_read_file("/sd/text/Locked.epub.txt", g_text, sizeof(g_text)), 3); /* left alone */
    fs_write_file("/sd/fake.epub", "this is not a zip file at all, just some text", 45);
    CHECK_EQ(convert("fake.epub"), ZIP_EFORMAT);
    CHECK(rb_error_text(RB_EDRM)[0] && rb_error_text(-99)[0]);
    CHECK(rb_needs_text("a.EPUB") && rb_needs_text("b.html") && rb_needs_text("c.htm"));
    CHECK(!rb_needs_text("d.txt") && !rb_needs_text("e.md") && !rb_needs_text("epub"));
}

static void test_toc_file(void)
{
    static char buf[RB_TOC_FILE_MAX];
    rb_toc_t t;
    memset(&t, 0, sizeof(t));
    snprintf(t.title, sizeof(t.title), "A \"quoted\" title");
    t.nch = 2;
    t.ch[0].at = 0;
    snprintf(t.ch[0].name, RB_NAME, "One");
    t.ch[1].at = 4321;
    snprintf(t.ch[1].name, RB_NAME, "Two, with \\ and \"");
    CHECK_EQ(rb_toc_save("/sd/toc.json", &t, 1234, 99), RB_OK);
    CHECK(rb_toc_load_buf("/sd/toc.json", &g_toc, 1234, 99, buf, sizeof(buf)));
    CHECK(!strcmp(g_toc.title, t.title) && g_toc.nch == 2 && g_toc.ch[1].at == 4321 &&
          !strcmp(g_toc.ch[1].name, t.ch[1].name));
    CHECK(!rb_toc_load_buf("/sd/toc.json", &g_toc, 1235, 99, buf, sizeof(buf))); /* changed */
    CHECK(!rb_toc_load_buf("/sd/toc.json", &g_toc, 1234, 98, buf, sizeof(buf)));
    CHECK(!rb_toc_load_buf("/sd/none.json", &g_toc, 1234, 99, buf, sizeof(buf)));
    char title[RB_TITLE];
    CHECK(rb_toc_title("/sd/toc.json", 1234, 99, title, sizeof(title)) && !strcmp(title, t.title));
    CHECK(!rb_toc_title("/sd/toc.json", 1, 99, title, sizeof(title)));
}

/* ---- the inflater on damaged data ---- */

typedef struct {
    const uint8_t *p;
    int n, pos;
} src_t;

static int src_read(void *ctx, uint8_t *buf, int cap)
{
    src_t *s = ctx;
    int k = s->n - s->pos < cap ? s->n - s->pos : cap;
    memcpy(buf, s->p + s->pos, (size_t)k);
    s->pos += k;
    return k;
}

static int count_write(void *ctx, const uint8_t *d, int n)
{
    (void)d;
    *(long *)ctx += n;
    return 0;
}

static void test_damaged(void)
{
    /* the long chapter's compressed bytes, straight from the archive */
    zip_t z;
    zip_entry_t e;
    static uint8_t dir[96 * 1024], comp[16 * 1024], bad[16 * 1024];
    CHECK_EQ(zip_open(&z, "/sd/The Clockmaker.epub", dir, sizeof(dir)), ZIP_OK);
    CHECK(zip_find(&z, "OEBPS/ch3.xhtml", &e));
    CHECK(e.method == 8 && e.csize < sizeof(comp));
    uint8_t h[30];
    hal_fs_seek(z.fd, e.offset);
    hal_fs_read(z.fd, h, 30);
    hal_fs_seek(z.fd, e.offset + 30 + (h[26] | h[27] << 8) + (h[28] | h[29] << 8));
    CHECK_EQ(hal_fs_read(z.fd, comp, (int)e.csize), (int)e.csize);
    zip_close(&z);

    inflate_t *inf = (inflate_t *)g_work;
    long got = 0;
    src_t s = {comp, (int)e.csize, 0};
    inf->read = src_read;
    inf->read_ctx = &s;
    inf->write = count_write;
    inf->write_ctx = &got;
    CHECK_EQ(inflate_run(inf), INFLATE_OK);
    CHECK_EQ(got, (long)e.usize);

    s.n = (int)e.csize / 2; /* cut short */
    s.pos = 0;
    CHECK_EQ(inflate_run(inf), INFLATE_EINPUT);

    uint32_t seed = 1;
    for (int round = 0; round < 300; round++) {
        memcpy(bad, comp, e.csize);
        for (int k = 0; k < 1 + round % 8; k++) {
            seed = seed * 1103515245u + 12345u;
            bad[(seed >> 8) % e.csize] ^= (uint8_t)(1u << (seed >> 4) % 8);
        }
        src_t b = {bad, (int)e.csize, 0};
        inf->read_ctx = &b;
        got = 0;
        int rc = inflate_run(inf);
        CHECK(rc == INFLATE_OK || rc == INFLATE_EDATA || rc == INFLATE_EINPUT);
    }
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_epub2();
    test_epub3();
    test_html();
    test_errors();
    test_toc_file();
    test_damaged();
    TEST_MAIN_END();
}
