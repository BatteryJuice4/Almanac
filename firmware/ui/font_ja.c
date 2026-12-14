#include "ui/font_ja.h"

#include <string.h>

#include "ui/fb.h"

enum { S_SMALL, S_STD, S_BOLD, S_LARGE, SIZES };

static const uint8_t *s_data;
static const uint16_t *s_codes;
static int s_n;

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool ui_ja_set(const uint8_t *data, uint32_t len)
{
    s_n = 0;
    if (!data || len < 8 + 8 * SIZES || memcmp(data, "JAF1", 4) ||
        (data[6] | data[7] << 8) != SIZES) {
        return false;
    }
    int n = data[4] | data[5] << 8;
    for (int i = 0; i < SIZES; i++) {
        const uint8_t *z = data + 8 + 8 * i;
        if (get32(z + 4) + (uint32_t)n * z[1] * ((z[0] + 7u) / 8u) > len) {
            return false;
        }
    }
    s_data = data;
    s_codes = (const uint16_t *)(const void *)(data + 8 + 8 * SIZES);
    s_n = n;
    return true;
}

static int size_of(const ui_font_t *f)
{
    return f == &ui_font_std     ? S_STD
           : f == &ui_font_bold  ? S_BOLD
           : f == &ui_font_small ? S_SMALL
           : f == &ui_font_large ? S_LARGE
                                 : -1; /* the Terminal's cells are too small */
}

/* U+FF61..FF9F, half-width katakana, as the full-width ones. */
static const uint16_t k_half[] = {
    0x3002, 0x300C, 0x300D, 0x3001, 0x30FB, 0x30F2, 0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9,
    0x30E3, 0x30E5, 0x30E7, 0x30C3, 0x30FC, 0x30A2, 0x30A4, 0x30A6, 0x30A8, 0x30AA, 0x30AB,
    0x30AD, 0x30AF, 0x30B1, 0x30B3, 0x30B5, 0x30B7, 0x30B9, 0x30BB, 0x30BD, 0x30BF, 0x30C1,
    0x30C4, 0x30C6, 0x30C8, 0x30CA, 0x30CB, 0x30CC, 0x30CD, 0x30CE, 0x30CF, 0x30D2, 0x30D5,
    0x30D8, 0x30DB, 0x30DE, 0x30DF, 0x30E0, 0x30E1, 0x30E2, 0x30E4, 0x30E6, 0x30E8, 0x30E9,
    0x30EA, 0x30EB, 0x30EC, 0x30ED, 0x30EF, 0x30F3, 0x309B, 0x309C};

const ui_glyph_t *ui_ja_glyph(const ui_font_t *f, uint32_t cp)
{
    static ui_glyph_t s_made[4];
    static unsigned s_next;
    int z = size_of(f);
    if (!s_n || z < 0 || cp < 0x2010 || cp > 0xFFFF) {
        return NULL;
    }
    if (cp >= 0xFF61 && cp <= 0xFF9F) {
        cp = k_half[cp - 0xFF61];
    }
    int lo = 0, hi = s_n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (s_codes[mid] < cp) {
            lo = mid + 1;
        } else if (s_codes[mid] > cp) {
            hi = mid - 1;
        } else {
            ui_glyph_t *g = &s_made[s_next++ % 4];
            uint8_t w = s_data[8 + 8 * z];
            *g = (ui_glyph_t){UI_JA_GLYPH | (uint32_t)mid, w, (uint8_t)(w + (z == S_BOLD))};
            return g;
        }
    }
    return NULL;
}

void ui_ja_draw(const ui_font_t *f, const ui_glyph_t *g, int x, int y, ui_color_t c)
{
    int z = size_of(f);
    if (z < 0) {
        return;
    }
    const uint8_t *h = s_data + 8 + 8 * z;
    int stride = (h[0] + 7) / 8;
    const uint8_t *bits =
        s_data + get32(h + 4) + (g->offset & ~UI_JA_GLYPH) * (uint32_t)(h[1] * stride);
    ui_fb_bitmap(x, y + f->ascent - h[2], bits, h[0], h[1], stride, c);
}

/* ---- Where lines may break ---------------------------------------------------------------- */

static bool wide(uint32_t c)
{
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0xAC00 && c <= 0xD7AF);
}

static bool in(const uint16_t *set, int n, uint32_t c)
{
    for (int i = 0; i < n; i++) {
        if (set[i] == c) {
            return true;
        }
    }
    return false;
}

bool ui_break_between(uint32_t a, uint32_t b)
{
    /* 、。々〉》」』】〕〜゛゜ゝゞ・ーヽヾ！），．：；？］｝～ and the ASCII and half-width ones */
    static const uint16_t no_start[] = {
        0x3001, 0x3002, 0x3005, 0x3009, 0x300B, 0x300D, 0x300F, 0x3011, 0x3015, 0x301C, 0x309B,
        0x309C, 0x309D, 0x309E, 0x30FB, 0x30FC, 0x30FD, 0x30FE, 0xFF01, 0xFF09, 0xFF0C, 0xFF0E,
        0xFF1A, 0xFF1B, 0xFF1F, 0xFF3D, 0xFF5D, 0xFF5E, 0xFF61, 0xFF63, 0xFF64, 0xFF70, 0xFF9E,
        0xFF9F, 0x2019, 0x201D, 0x2026, '!',    ')',    ',',    '.',    ':',    ';',    '?',
        ']',    '}',    '%',
        /* small kana */
        0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E, 0x30A1,
        0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, 0x30F5, 0x30F6};
    /* 〈《「『【〔（［｛ */
    static const uint16_t no_end[] = {0x3008, 0x300A, 0x300C, 0x300E, 0x3010, 0x3014, 0xFF08,
                                      0xFF3B, 0xFF5B, 0xFF62, 0x2018, 0x201C, '(',    '[',
                                      '{'};
    return (wide(a) || wide(b)) && a != ' ' && b != ' ' &&
           !in(no_start, (int)(sizeof(no_start) / sizeof(no_start[0])), b) &&
           !in(no_end, (int)(sizeof(no_end) / sizeof(no_end[0])), a);
}
