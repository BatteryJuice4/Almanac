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
 * Text is ASCII for now; other bytes draw as '?'.
 * Coordinates are the top-left of the line box; the baseline is at y + ascent.
 */
#ifndef PDA_UI_FONT_H
#define PDA_UI_FONT_H

#include <stdint.h>

#include "ui/color.h"

typedef struct {
    uint16_t offset; /* into bits[] */
    uint8_t width;   /* ink columns */
    uint8_t advance; /* width + spacing */
} ui_glyph_t;

typedef struct {
    const char *name;
    uint8_t height;      /* rows per glyph */
    uint8_t ascent;      /* rows above the baseline */
    uint8_t cap_height;  /* rows of ink in 'H' (ends at the baseline) */
    uint8_t line_height; /* height + leading */
    uint8_t first;       /* first character code */
    uint8_t count;
    const ui_glyph_t *glyphs;
    const uint8_t *bits; /* per glyph: height rows of (width + 7) / 8 bytes, MSB first */
} ui_font_t;

extern const ui_font_t ui_font_std;
extern const ui_font_t ui_font_bold;
extern const ui_font_t ui_font_small;
extern const ui_font_t ui_font_large;
extern const ui_font_t ui_font_term; /* the Terminal's: 3 px wide, monospaced, line 8 */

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

/* Draws s, cut with "..." if it is wider than max_w. Returns the x after the text. */
int ui_text_draw_trunc(const ui_font_t *f, int x, int y, const char *s, int max_w,
                       ui_color_t c);

/*
 * Word-wraps s into max_w. Calls line(ctx, start, len) for each line (len excludes the
 * break). Explicit '\n' starts a new line. Returns the number of lines.
 */
int ui_text_wrap(const ui_font_t *f, const char *s, int max_w,
                 void (*line)(void *ctx, const char *start, int len), void *ctx);

#endif /* PDA_UI_FONT_H */
