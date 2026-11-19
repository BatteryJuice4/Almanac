/*
 * gallery — developer app that shows every font and widget, one page at a time.
 * The screenshot tests in tests/ui/ drive it; left/right change pages.
 */
#include "apps/gallery/gallery.h"

#include <stddef.h>

#include "ui/fb.h"
#include "ui/font.h"

typedef struct {
    const char *name;
    void (*draw)(void);
} page_t;

static int s_page;

/* ---- Fonts page ------------------------------------------------------------------------ */

typedef struct {
    const ui_font_t *font;
    int x, y;
} wrap_ctx_t;

static void wrap_line(void *ctx, const char *start, int len)
{
    wrap_ctx_t *w = ctx;
    ui_text_draw_n(w->font, w->x, w->y, start, len, UI_BLACK);
    w->y += w->font->line_height;
}

static int specimen(const ui_font_t *f, int y, const char *text)
{
    ui_text_draw(&ui_font_small, 4, y, f->name, UI_BLUE);
    ui_fb_hline(4 + ui_text_width(&ui_font_small, f->name) + 4, y + 5, 200, UI_BLUE);
    y += ui_font_small.line_height;
    wrap_ctx_t w = {f, 4, y};
    ui_text_wrap(f, text, UI_FB_WIDTH - 8, wrap_line, &w);
    return w.y + 2;
}

static void draw_fonts(void)
{
    static const char ascii[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz "
                                "0123456789 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
    int y = 2;
    y = specimen(&ui_font_std, y, ascii);
    y = specimen(&ui_font_std, y, "The quick brown fox jumps over the lazy dog. Meet at 10:30?");
    y = specimen(&ui_font_bold, y, ascii);
    y = specimen(&ui_font_small, y, ascii);
    y = specimen(&ui_font_large, y, "Large 0123456789 AaBbGgJjQqRr 12:45 pm");
    ui_text_draw_trunc(&ui_font_std, 4, y, "Truncated text that is far too long to fit", 150,
                       UI_RED);
}

/* ---- Pages ----------------------------------------------------------------------------- */

static const page_t s_pages[] = {
    {"fonts", draw_fonts},
};
#define PAGE_COUNT ((int)(sizeof(s_pages) / sizeof(s_pages[0])))

static void draw_page(void)
{
    ui_fb_set_clip(NULL);
    ui_fb_clear(UI_WHITE);
    s_pages[s_page].draw();
}

static void gallery_start(void)
{
    draw_page();
}

static void gallery_handle(const evt_t *e)
{
    if (e->type != EVT_KEY_DOWN) {
        return;
    }
    if (e->key.code == KEY_RIGHT) {
        s_page = (s_page + 1) % PAGE_COUNT;
        draw_page();
    } else if (e->key.code == KEY_LEFT) {
        s_page = (s_page + PAGE_COUNT - 1) % PAGE_COUNT;
        draw_page();
    }
}

const os_app_t gallery_app = {
    .name = "gallery",
    .title = "Gallery",
    .start = gallery_start,
    .handle = gallery_handle,
    .flags = OS_APP_HIDDEN,
};
