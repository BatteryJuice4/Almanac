/*
 * font.h — original bitmap fonts and text drawing.
 *
 * Fonts are drawn by hand in assets/fonts/<name>.font and converted by tools/fontconv.py into
 * assets/gen/fonts.c (checked in, so builds need no Python):
 *   ui_font_std    standard text, cap height 10, line 16
 *   ui_font_bold   std with doubled strokes (titles, labels), line 16
 *   ui_font_small  captions and silkscreen labels, cap height 7, line 11
 *   ui_font_large  2x smoothed small (clock, calculator), cap height 14, line 22
 *   ui_font_term   the Terminal's monospaced font, every glyph 3 wide, cap height 5, line 8
 *
 * Text is UTF-8 (docs/unicode.md); lengths are in bytes and are never cut inside a
 * character. A character a font lacks draws as its letter without accents (ui_char_base),
 * else as a box; a combining accent it lacks draws as nothing.
 * Coordinates are the top-left of the line box; the baseline is at y + ascent.
 */
#ifndef PDA_UI_FONT_H
#define PDA_UI_FONT_H

#include <stdint.h>

#include "ui/color.h"

typedef struct {
    uint32_t offset; /* into bits[] */
    uint8_t width;   /* ink columns */
    uint8_t advance; /* width + spacing */
} ui_glyph_t;

/* count glyphs for code points first.., starting at glyphs[index]. Sorted, not overlapping. */
typedef struct {
    uint32_t first;
    uint16_t count;
    uint16_t index;
} ui_font_range_t;

typedef struct {
    const char *name;
    uint8_t height;      /* rows per glyph */
    uint8_t ascent;      /* rows above the baseline */
    uint8_t cap_height;  /* rows of ink in 'H' (ends at the baseline) */
    uint8_t line_height; /* height + leading */
    uint16_t nranges;
    const ui_font_range_t *ranges;
    const ui_glyph_t *glyphs;
    const uint8_t *bits; /* per glyph: height rows of (width + 7) / 8 bytes, MSB first */
} ui_font_t;

extern const ui_font_t ui_font_std;
extern const ui_font_t ui_font_bold;
extern const ui_font_t ui_font_small;
extern const ui_font_t ui_font_large;
extern const ui_font_t ui_font_term; /* the Terminal's: 3 px wide, monospaced, line 8 */

/* Generated with the fonts: (code point, its letter without accents), sorted. */
extern const uint16_t ui_font_bases[][2];
extern const int ui_font_nbases;

/* The glyph that draws code point cp in f: its own, else its base letter's, else the box
 * (U+FFFD). NULL for a combining mark (U+0300-U+036F) the font has no glyph for. */
const ui_glyph_t *ui_font_glyph(const ui_font_t *f, uint32_t cp);

/* Whether f has a glyph of its own for cp. */
int ui_font_has(const ui_font_t *f, uint32_t cp);

/* cp's letter without accents ('é' -> 'e', 'ł' -> 'l', '“' -> '"'), or cp itself. */
uint32_t ui_char_base(uint32_t cp);

/* Draws glyph g of f with its top-left at x, y. */
void ui_glyph_draw(const ui_font_t *f, const ui_glyph_t *g, int x, int y, ui_color_t c);
/* The same, slanted (italic): rows above the baseline move right, a pixel every few rows,
 * rows below it left. Japanese glyphs are drawn upright. */
void ui_glyph_draw_slant(const ui_font_t *f, const ui_glyph_t *g, int x, int y, ui_color_t c);

/* Width in pixels of the first n bytes of s (n < 0: whole string). No trailing spacing. */
int ui_text_width_n(const ui_font_t *f, const char *s, int n);
static inline int ui_text_width(const ui_font_t *f, const char *s)
{
    return ui_text_width_n(f, s, -1);
}

/* Draws n bytes of s (n < 0: whole string). Returns the x after the last glyph. */
int ui_text_draw_n(const ui_font_t *f, int x, int y, const char *s, int n, ui_color_t c);
static inline int ui_text_draw(const ui_font_t *f, int x, int y, const char *s, ui_color_t c)
{
    return ui_text_draw_n(f, x, y, s, -1, c);
}

/* Top y that visually centers capital letters in a box of height h starting at y. */
static inline int ui_text_center_y(const ui_font_t *f, int y, int h)
{
    return y + (h - f->cap_height + 1) / 2 - (f->ascent - f->cap_height);
}

/* Number of leading bytes of s that fit in max_w pixels. */
int ui_text_fit(const ui_font_t *f, const char *s, int max_w);

/* The font to write s in max_w pixels with: f, or the small one if s is a translation and does
 * not fit (the forms are designed for the English words). */
const ui_font_t *ui_font_fit(const ui_font_t *f, const char *s, int max_w);

/* Text drawn cut short with "..." (a translation too long for its place): the simulator's
 * language check (script `cuts`, Almanac Studio) listens; NULL stops it. Nothing on the device. */
typedef void (*ui_cut_hook_t)(const char *text, int x, int y, int w);
void ui_set_cut_hook(ui_cut_hook_t hook);
void ui_note_cut(const char *text, int len, int x, int y, int w);

/* Draws s, cut with "..." if it is wider than max_w. Returns the x after the text. */
int ui_text_draw_trunc(const ui_font_t *f, int x, int y, const char *s, int max_w,
                       ui_color_t c);

/* Where to end a line of s of which `fit` bytes fit: at the last space, or between two
 * characters of a language written without spaces; else at `fit` (at least one character). */
int ui_text_break(const char *s, int fit);

/*
 * Word-wraps s into max_w. Calls line(ctx, start, len) for each line (len excludes the
 * break). Explicit '\n' starts a new line. Returns the number of lines.
 */
int ui_text_wrap(const ui_font_t *f, const char *s, int max_w,
                 void (*line)(void *ctx, const char *start, int len), void *ctx);

#endif /* PDA_UI_FONT_H */
