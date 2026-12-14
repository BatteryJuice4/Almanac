#include "ui/font.h"

#include <string.h>

#include "ui/fb.h"
#include "os/tr.h"
#include "ui/utf8.h"

static const ui_glyph_t *own(const ui_font_t *f, uint32_t cp)
{
    /* Nearly all text is ASCII, the first range. */
    if (f->nranges && cp - f->ranges[0].first < f->ranges[0].count) {
        return &f->glyphs[f->ranges[0].index + (cp - f->ranges[0].first)];
    }
    int lo = 0, hi = f->nranges - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const ui_font_range_t *r = &f->ranges[mid];
        if (cp < r->first) {
            hi = mid - 1;
        } else if (cp >= r->first + r->count) {
            lo = mid + 1;
        } else {
            return &f->glyphs[r->index + (cp - r->first)];
        }
    }
    return NULL;
}

uint32_t ui_char_base(uint32_t cp)
{
    if (cp < 0xA0 || cp > 0xFFFF) {
        return cp;
    }
    int lo = 0, hi = ui_font_nbases - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t k = ui_font_bases[mid][0];
        if (cp < k) {
            hi = mid - 1;
        } else if (cp > k) {
            lo = mid + 1;
        } else {
            return ui_font_bases[mid][1];
        }
    }
    return cp;
}

int ui_font_has(const ui_font_t *f, uint32_t cp)
{
    return own(f, cp) != NULL;
}

const ui_glyph_t *ui_font_glyph(const ui_font_t *f, uint32_t cp)
{
    const ui_glyph_t *g = own(f, cp);
    if (g) {
        return g;
    }
    uint32_t b = ui_char_base(cp);
    if (b != cp && (g = own(f, b)) != NULL) {
        return g;
    }
    if (cp >= 0x300 && cp <= 0x36F) {
        return NULL;
    }
    g = own(f, UTF8_BAD);
    return g ? g : own(f, '?');
}

void ui_glyph_draw(const ui_font_t *f, const ui_glyph_t *g, int x, int y, ui_color_t c)
{
    if (g && g->width) {
        ui_fb_bitmap(x, y, f->bits + g->offset, g->width, f->height, (g->width + 7) / 8, c);
    }
}

int ui_text_width_n(const ui_font_t *f, const char *s, int n)
{
    s = n < 0 ? tr_fixed(s) : s;
    int w = 0, last_spacing = 0, len;
    for (int i = 0; (n < 0 || i < n) && s[i]; i += len) {
        const ui_glyph_t *g = ui_font_glyph(f, utf8_decode(s + i, n < 0 ? -1 : n - i, &len));
        if (g) {
            w += g->advance;
            last_spacing = g->advance - g->width;
        }
    }
    return w - last_spacing;
}

int ui_text_draw_n(const ui_font_t *f, int x, int y, const char *s, int n, ui_color_t c)
{
    s = n < 0 ? tr_fixed(s) : s;
    int end = x, len;
    for (int i = 0; (n < 0 || i < n) && s[i]; i += len) {
        const ui_glyph_t *g = ui_font_glyph(f, utf8_decode(s + i, n < 0 ? -1 : n - i, &len));
        if (g) {
            ui_glyph_draw(f, g, x, y, c);
            end = x + g->width;
            x += g->advance;
        }
    }
    return end;
}

int ui_text_fit(const ui_font_t *f, const char *s, int max_w)
{
    int w = 0, i = 0, len;
    for (; s[i]; i += len) {
        const ui_glyph_t *g = ui_font_glyph(f, utf8_decode(s + i, -1, &len));
        if (g) {
            if (w + g->width > max_w) {
                break;
            }
            w += g->advance;
        }
    }
    return i;
}

/* The blank columns after the last character of s's first n bytes. */
static int trailing_space(const ui_font_t *f, const char *s, int n)
{
    if (n <= 0) {
        return 0;
    }
    const ui_glyph_t *g = ui_font_glyph(f, utf8_decode(s + utf8_prev(s, n), -1, NULL));
    return g ? g->advance - g->width : 0;
}

const ui_font_t *ui_font_fit(const ui_font_t *f, const char *s, int max_w)
{
    bool ours = s >= tr_text && s < tr_text + tr_text_len;
    return ours && f != &ui_font_small && ui_text_width(f, s) > max_w ? &ui_font_small : f;
}

int ui_text_draw_trunc(const ui_font_t *f, int x, int y, const char *s, int max_w,
                       ui_color_t c)
{
    s = tr_fixed(s);
    const ui_font_t *small = ui_font_fit(f, s, max_w);
    y += f->ascent - small->ascent; /* on the same line */
    f = small;
    if (ui_text_width(f, s) <= max_w) {
        return ui_text_draw(f, x, y, s, c);
    }
    int dots = ui_text_width(f, "...") + trailing_space(f, ".", 1);
    int n = ui_text_fit(f, s, max_w - dots);
    while (n > 0 && s[n - 1] == ' ') {
        n--;
    }
    int end = ui_text_draw_n(f, x, y, s, n, c);
    int dx = n ? end + trailing_space(f, s, n) : x;
    return ui_text_draw(f, dx, y, "...", c);
}

int ui_text_wrap(const ui_font_t *f, const char *s, int max_w,
                 void (*line)(void *ctx, const char *start, int len), void *ctx)
{
    int lines = 0;
    s = tr_fixed(s);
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
                len = fit > 0 ? fit : utf8_next(s, 0, -1); /* one long word: break it */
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
