#include "ui/font.h"

#include <string.h>

#include "ui/fb.h"
#include "ui/theme.h"
#include "os/tr.h"
#include "ui/font_ja.h"
#include "ui/utf8.h"

/* (A Japanese character is drawn by ui/font_ja.c, after the fonts' own.) */
/* Bold text (ui/theme.h): the standard font's letters from the bold one. Everything that reads
 * a font's glyphs or bits goes through this, so sizes and pictures always agree. */
static inline const ui_font_t *letters(const ui_font_t *f)
{
    return f == &ui_font_std && ui_bold_text() ? &ui_font_bold : f;
}

static const ui_glyph_t *own(const ui_font_t *f, uint32_t cp)
{
    f = letters(f);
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
    return own(f, cp) != NULL || ui_ja_glyph(letters(f), cp) != NULL;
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
    g = ui_ja_glyph(letters(f), cp);
    if (g) {
        return g;
    }
    g = own(f, UTF8_BAD);
    return g ? g : own(f, '?');
}

void ui_glyph_draw(const ui_font_t *f, const ui_glyph_t *g, int x, int y, ui_color_t c)
{
    f = letters(f);
    if (g && (g->offset & UI_JA_GLYPH)) {
        ui_ja_draw(f, g, x, y, c);
    } else if (g && g->width) {
        ui_fb_bitmap(x, y, f->bits + g->offset, g->width, f->height, (g->width + 7) / 8, c);
    }
}

void ui_glyph_draw_slant(const ui_font_t *f, const ui_glyph_t *g, int x, int y, ui_color_t c)
{
    f = letters(f);
    if (!g || !g->width || (g->offset & UI_JA_GLYPH)) {
        ui_glyph_draw(f, g, x, y, c);
        return;
    }
    int stride = (g->width + 7) / 8;
    int step = f->height >= 14 ? 4 : 3; /* rows a pixel: about 1 in 4, as print italics */
    for (int row = 0; row < f->height; row++) {
        int d = f->ascent - 1 - row;
        int shift = d >= 0 ? d / step : -((-d + step - 1) / step);
        ui_fb_bitmap(x + shift, y + row, f->bits + g->offset + row * stride, g->width, 1, stride,
                     c);
    }
}

/* The glyph of the character at s (n bytes left; < 0: to its NUL). A character cut off by the
 * end of the text, as a full buffer leaves it, is not drawn. */
static const ui_glyph_t *glyph_at(const ui_font_t *f, const char *s, int n, int *len)
{
    uint8_t c = (uint8_t)s[0];
    if (c >= 0xC2 && c < 0xF5) {
        int k = 1, need = c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        while (k < need && (n < 0 || k < n) && ((uint8_t)s[k] & 0xC0) == 0x80) {
            k++;
        }
        if (k < need && ((n >= 0 && k >= n) || !s[k])) {
            *len = k;
            return NULL;
        }
    }
    return ui_font_glyph(f, utf8_decode(s, n, len));
}

int ui_text_width_n(const ui_font_t *f, const char *s, int n)
{
    s = n < 0 ? tr_fixed(s) : s;
    int w = 0, last_spacing = 0, len;
    for (int i = 0; (n < 0 || i < n) && s[i]; i += len) {
        const ui_glyph_t *g = glyph_at(f, s + i, n < 0 ? -1 : n - i, &len);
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
        const ui_glyph_t *g = glyph_at(f, s + i, n < 0 ? -1 : n - i, &len);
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
        const ui_glyph_t *g = glyph_at(f, s + i, -1, &len);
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

static ui_cut_hook_t s_cut_hook;

void ui_set_cut_hook(ui_cut_hook_t hook)
{
    s_cut_hook = hook;
}

void ui_note_cut(const char *text, int len, int x, int y, int w)
{
    if (s_cut_hook) {
        char t[160];
        int n = len < 0 || len >= (int)sizeof(t) ? (int)strnlen(text, sizeof(t) - 1) : len;
        memcpy(t, text, (size_t)n);
        t[n] = '\0';
        s_cut_hook(t, x, y, w);
    }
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
    ui_note_cut(s, -1, x, y, max_w);
    int dots = ui_text_width(f, "...") + trailing_space(f, ".", 1);
    int n = ui_text_fit(f, s, max_w - dots);
    while (n > 0 && s[n - 1] == ' ') {
        n--;
    }
    int end = ui_text_draw_n(f, x, y, s, n, c);
    int dx = n ? end + trailing_space(f, s, n) : x;
    return ui_text_draw(f, dx, y, "...", c);
}

int ui_text_break(const char *s, int fit)
{
    for (int i = fit; i > 0;) {
        if (s[i] == ' ') {
            return i;
        }
        int p = utf8_prev(s, i);
        if (((uint8_t)s[p] >= 0xE2 || (uint8_t)s[i] >= 0xE2) &&
            ui_break_between(utf8_decode(s + p, -1, NULL), utf8_decode(s + i, -1, NULL))) {
            return i;
        }
        i = p;
    }
    return fit > 0 ? fit : utf8_next(s, 0, -1); /* one long word: break it */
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
            len = ui_text_break(s, fit);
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
