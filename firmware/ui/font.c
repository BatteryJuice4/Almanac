#include "ui/font.h"

#include <string.h>

#include "ui/fb.h"

static const ui_glyph_t *glyph(const ui_font_t *f, unsigned char ch)
{
    if (ch < f->first || ch >= f->first + f->count) {
        ch = '?';
    }
    return &f->glyphs[ch - f->first];
}

int ui_text_width_n(const ui_font_t *f, const char *s, int n)
{
    int w = 0, last_spacing = 0;
    for (int i = 0; s[i] && (n < 0 || i < n); i++) {
        const ui_glyph_t *g = glyph(f, (unsigned char)s[i]);
        w += g->advance;
        last_spacing = g->advance - g->width;
    }
    return w - last_spacing;
}

int ui_text_draw_n(const ui_font_t *f, int x, int y, const char *s, int n, ui_color_t c)
{
    int end = x;
    for (int i = 0; s[i] && (n < 0 || i < n); i++) {
        const ui_glyph_t *g = glyph(f, (unsigned char)s[i]);
        if (g->width) {
            ui_fb_bitmap(x, y, f->bits + g->offset, g->width, f->height, (g->width + 7) / 8, c);
        }
        end = x + g->width;
        x += g->advance;
    }
    return end;
}

int ui_text_fit(const ui_font_t *f, const char *s, int max_w)
{
    int w = 0, i = 0;
    for (; s[i]; i++) {
        const ui_glyph_t *g = glyph(f, (unsigned char)s[i]);
        if (w + g->width > max_w) {
            break;
        }
        w += g->advance;
    }
    return i;
}

int ui_text_draw_trunc(const ui_font_t *f, int x, int y, const char *s, int max_w,
                       ui_color_t c)
{
    if (ui_text_width(f, s) <= max_w) {
        return ui_text_draw(f, x, y, s, c);
    }
    int dots = ui_text_width(f, "...") + glyph(f, '.')->advance - glyph(f, '.')->width;
    int n = ui_text_fit(f, s, max_w - dots);
    while (n > 0 && s[n - 1] == ' ') {
        n--;
    }
    int end = ui_text_draw_n(f, x, y, s, n, c);
    int dx = n ? end + (glyph(f, s[n - 1])->advance - glyph(f, s[n - 1])->width) : x;
    return ui_text_draw(f, dx, y, "...", c);
}

int ui_text_wrap(const ui_font_t *f, const char *s, int max_w,
                 void (*line)(void *ctx, const char *start, int len), void *ctx)
{
    int lines = 0;
    while (*s) {
        /* Longest prefix up to a newline that fits. */
        int nl = (int)strcspn(s, "\n");
        int fit = ui_text_fit(f, s, max_w);
        int len;
        if (fit >= nl) {
            len = nl;
        } else {
            len = fit;
            while (len > 0 && s[len] != ' ') {
                len--;
            }
            if (len == 0) {
                len = fit > 0 ? fit : 1; /* one long word: break it */
            }
        }
        int skip = len;
        int vis = len;
        while (vis > 0 && s[vis - 1] == ' ') {
            vis--;
        }
        if (line) {
            line(ctx, s, vis);
        }
        lines++;
        s += skip;
        if (*s == '\n') {
            s++;
        } else {
            while (*s == ' ') {
                s++;
            }
        }
    }
    return lines;
}
