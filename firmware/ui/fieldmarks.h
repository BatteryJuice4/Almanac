/*
 * fieldmarks.h — Markdown's check boxes and wiki links in a text field (ui_field_t.marks).
 *
 * A line that starts (after up to eight spaces) with "- [ ] " or "* [ ] " is a check box,
 * ticked with "[x]" or "[X]" (GitHub's task lists). "[[Name]]" on one line is a link to the
 * memo called Name (Obsidian's wiki links). The text stays exactly as typed: fields with
 * marks draw the box over its letters, underline links, and turn a tap on them into a tick
 * or EVT_FLD_LINK. No HAL or OS: the PC's code may use it too.
 */
#ifndef PDA_UI_FIELDMARKS_H
#define PDA_UI_FIELDMARKS_H

#include <stdbool.h>

enum { UI_BOX_NONE = 0, UI_BOX_OPEN, UI_BOX_TICKED };

/* The box of the line starting at ls (the start of the text or just after '\n'): UI_BOX_*,
 * and its letters [*a, *b) ("- [ ]"; b is just after ']'). */
int ui_mark_box(const char *t, int len, int ls, int *a, int *b);

/* The link around byte at: true and its name's bytes [*a, *b) (inside the brackets). */
bool ui_mark_link_at(const char *t, int len, int at, int *a, int *b);

/* The first link ending after from and starting before to: true and [*a, *b) the whole
 * link with its brackets. */
bool ui_mark_link_next(const char *t, int from, int to, int *a, int *b);

/* The start of the line holding byte at. */
int ui_mark_line_start(const char *t, int at);

/* What Return types after the line holding the cursor: "- [ ] " (with its indent) after a
 * box line with text, into out; "" none. *clear: the line is a box and nothing else (Return
 * takes the box away instead), its [*a, *b). */
int ui_mark_continue(const char *t, int len, int cursor, char *out, int cap, bool *clear, int *a,
                     int *b);

#endif
