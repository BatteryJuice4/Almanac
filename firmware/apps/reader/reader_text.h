/*
 * reader_text.h — Reader's line layout, straight from a file's raw bytes so positions
 * stay file offsets (for bookmarks and paging).
 *
 * Text is UTF-8 (a Latin-1 file shows "?" for its accented letters). The fonts have only
 * ASCII, so common characters are shown as their nearest ASCII: curly quotes as straight
 * ones, dashes as "-", "..." for an ellipsis, accented Latin letters without the accent;
 * anything else as "?". A paragraph starting with "#" (a Markdown heading) is drawn bold
 * without its "#" marks. Tabs show as a space, "\r" is ignored.
 */
#ifndef PDA_APP_READER_TEXT_H
#define PDA_APP_READER_TEXT_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/color.h"
#include "ui/font.h"

typedef struct {
    int start; /* first byte drawn (after any heading marks) */
    int len;   /* bytes drawn */
    int next;  /* where the next line starts */
    bool bold; /* a heading */
} rt_line_t;

/*
 * Lays out the line starting at buf[pos] (n bytes in buf; NUL not needed) in max_w
 * pixels. `para` says pos starts a paragraph (start of file or after a line break) and
 * `bold` whether the previous line was part of a heading paragraph. Returns false if pos
 * is at the end, or if the line might go past the end of buf and `more` (the file goes
 * on) is set: then read further and try again.
 */
bool rt_line(const ui_font_t *font, const ui_font_t *bold_font, const char *buf, int n, int pos,
             bool para, bool bold, bool more, int max_w, rt_line_t *out);

/* Draws a laid-out line. */
void rt_draw(const ui_font_t *f, int x, int y, const char *buf, const rt_line_t *l,
             ui_color_t c);

/* What is shown for the UTF-8 character at s (n bytes left): the character itself if the
 * fonts draw it, "" for zero-width ones, else "?"; *used = its byte count. */
const char *rt_char(const char *s, int n, int *used);

#endif
