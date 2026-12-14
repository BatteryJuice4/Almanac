/*
 * font_ja.h — the Japanese characters of the UI fonts (docs/unicode.md "Japanese"): kana, the
 * 6,355 kanji of JIS X 0208 and its signs, from assets/fonts/ja/ja.font (tools/jafont.py), read
 * in place in the flash. ui/font.c asks here for what a font does not draw itself.
 */
#ifndef PDA_UI_FONT_JA_H
#define PDA_UI_FONT_JA_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/font.h"

/* Sets the file (kept, not copied). Without it (Almanac Desktop) these characters are boxes. */
bool ui_ja_set(const uint8_t *data, uint32_t len);

/* cp's glyph for font f, or NULL. Good until a few more are asked for (it is made as needed);
 * from the UI's task only. Half-width katakana give the full-width ones. */
const ui_glyph_t *ui_ja_glyph(const ui_font_t *f, uint32_t cp);

/* Draws one of them (ui_glyph_draw calls this for the glyphs above). */
#define UI_JA_GLYPH 0x80000000u /* in ui_glyph_t.offset */
void ui_ja_draw(const ui_font_t *f, const ui_glyph_t *g, int x, int y, ui_color_t c);

/* Whether a line may end between the characters a and b without a space: next to a Chinese or
 * Japanese character, but no line starts with a closing mark or a small kana, or ends with an
 * opening bracket. */
bool ui_break_between(uint32_t a, uint32_t b);

#endif
