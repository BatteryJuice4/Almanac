/*
 * rich.h — styled text views (UI_RICH, pda.h revision 22): a few kilobytes of light
 * Markdown shown wrapped and scrolled, with links.
 *
 * The markup, as in Markdown: lines next to each other join into one paragraph and a
 * blank line starts the next; a block starts with its mark:
 *   # Heading          the large font        ## Heading    bold, a rule under it
 *   - item, * item     a bullet              1. item       a number, the rest hangs
 *   > quote            indented, a bar       ---           a rule across
 *   (a blank line)     a small gap between paragraphs
 *   : line             indented one step; wrapped lines hang one step further (poetry)
 *   :: line, ::: line  two and three steps                       (revision 35)
 * Lines indented under a list item carry it on; "> " lines next to each other make one
 * quote. A line ending in a lone \ breaks the line there instead of joining the next
 * (revision 35); the block goes on at its first line's indent.
 * Inside a line: **bold**, [link text](target), and \ before a character shows it as is.
 * Spans (revision 35), closed by "}" and ending with the line: {r|text} in the emphasis
 * colour (red on colour screens, plain in mono), {s|text} small and raised (verse
 * numbers), {1|text} {2|text} {3|text} marks (yellow, green and cyan behind the text on
 * colour screens; an underline, a box and a dotted underline in mono). Up to four nest;
 * a letter not listed makes a span that changes nothing.
 * Revision 43: {i|text} slanted (italic); a block whose text starts with {c| (after its
 * mark: "# {c|Title}") has each of its lines centred. On older devices both show plain.
 *
 * Everything here walks the text one displayed character at a time (rich_walk), so
 * drawing, hitting a link and finding text all agree on where each character is.
 */
#ifndef PDA_UI_RICH_H
#define PDA_UI_RICH_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

/* Where the text goes inside the widget: its rect less the margins and, when the content
 * is taller than the view, the scroll bar. */
ui_rect_t ui_rich_area(ui_widget_t *w);
/* The content's height in pixels at the area's width (cached until the text changes). */
int ui_rich_height(ui_widget_t *w);
/* The largest scroll (content height less the view's). */
int ui_rich_max_top(ui_widget_t *w);

/* Draws the text (not the frame or the scroll bar). */
void ui_rich_paint(ui_widget_t *w);
/* The link (1..) under a point on the screen, 0 if none. */
int ui_rich_link_at(ui_widget_t *w, int x, int y);
/* The i-th link in sight: its box (the first line of it) and its number in n; false past the
 * last. For a phone's keys. */
bool ui_rich_seen_link(ui_widget_t *w, int i, ui_rect_t *r, int *n);
/* Copies link n's target (from the text's "(...)") into out; its length, or -1. */
int ui_rich_link_target(const ui_rich_t *rt, int n, char *out, int cap);

/* Finds needle (case ignored) in the displayed text. dir 0: the first match; 1: the next
 * after the one shown (wrapping round); -1: the one before. Highlights it and scrolls it
 * into view (draw again after). Returns its number (1..) and the count in *count; 0 if
 * there is none (the highlight goes). An empty needle takes the highlight away. */
int ui_rich_find(ui_widget_t *w, const char *needle, int dir, int *count);
/* The same for the nth match (1..): nth, or 0 if there are fewer (the highlight goes). */
int ui_rich_find_nth(ui_widget_t *w, const char *needle, int nth);

/* The text changed: forget the cached layout. */
void ui_rich_changed(ui_rich_t *rt);

/* The view's text as plain text, without its markup (a line per paragraph); its length. */
int ui_rich_plain(const ui_rich_t *rt, char *out, int cap);

#endif
