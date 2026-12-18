/*
 * fieldrich.h — rich text in a field (pda.h revision 61): Markdown drawn as it reads while it is
 * edited. The text stays exactly as typed (an open format: Memo Pad's .md files read the same);
 * a field with ui_field_t.rich draws `**bold**` heavier, `*italic*` slanted, `~~struck~~`
 * through, `` `code` `` boxed, "# " lines as headings, "- " items with a bullet and "> " lines
 * with a bar, the marks themselves greyed. Every character keeps its width, so the cursor, the
 * wrapping and taps are a plain field's. The format commands put marks around the selection (or
 * take them away). No HAL or OS: the PC's code may use it too.
 */
#ifndef PDA_UI_FIELDRICH_H
#define PDA_UI_FIELDRICH_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/font.h"
#include "ui/form.h"

enum {
    UI_FMT_BOLD = 0x01,
    UI_FMT_ITALIC = 0x02,
    UI_FMT_STRIKE = 0x04,
    UI_FMT_CODE = 0x08,
    UI_FMT_HEADING = 0x10,
    UI_FMT_LIST = 0x20,
    UI_FMT_QUOTE = 0x40,
    UI_FMT_MARK = 0x80, /* spans only: the marks, drawn greyed */
};

typedef struct {
    uint16_t a, b; /* bytes [a, b) */
    uint8_t fmt;   /* UI_FMT_* */
} ui_rich_span_t;

/* The spans of the paragraph (a line between '\n's) [ps, pe) of t: at most max, in order. */
int ui_rich_spans(const char *t, int ps, int pe, ui_rich_span_t *out, int max);

/* The formats at byte `at` (inline ones around it, the line's kind). */
unsigned ui_rich_formats_at(const char *t, int len, int at);

/* Draws a laid-out line [ls, ls + ll) of field text t (len bytes) over its plain drawing at ax, y
 * (line height lh) with its formats. */
void ui_rich_draw_line(const ui_font_t *fn, const char *t, int len, int ls, int ll, int ax, int y,
                       int lh, ui_color_t fg);

/* Applies a format (one UI_FMT_*, not MARK) to fd's selection or the cursor's line: marks put
 * around the selection (or an empty pair at the cursor), or taken away when they are there; a
 * line kind put at the start of each line touched, or taken away. Noted for undo. False if
 * nothing changed (no room, or read-only). */
bool ui_rich_format(ui_field_t *fd, unsigned fmt);

#endif
