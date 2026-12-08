/*
 * form_more.h — the controls added with pda.h revision 9 (charts, system icons, month
 * calendars, keypads) and the label shapes (badge, rule, group box, seven-segment digits).
 * Internal to the form code (ui/form.c); apps reach them through pda.h.
 */
#ifndef PDA_UI_FORM_MORE_H
#define PDA_UI_FORM_MORE_H

#include "ui/form.h"

/* A part of a month or keypad under the pen: a day (1..31) or a key (0..), or one of: */
#define UI_MORE_NONE (-100)
#define UI_MORE_PREV (-1) /* the month's < */
#define UI_MORE_NEXT (-2) /* the month's > */

/* Draws a chart, icon, month or keypad; `part` is the one held down (UI_MORE_NONE). */
void ui_more_draw(ui_widget_t *w, int part);
/* The part at x, y (UI_MORE_NONE if none). */
int ui_more_part(const ui_widget_t *w, int x, int y);
/* The pen was lifted on `part`: choose the day, change the month, type the key. */
void ui_more_tap(ui_widget_t *w, int part);

/* Draws a label with a shape (UI_S_LABEL_SHAPE bits set) in font fn. */
void ui_more_label(const ui_widget_t *w, const ui_font_t *fn);

/* The system icons (assets/gen/sysicons.c): 16 x 16, rows of 2 bytes. */
extern const int ui_sysicon_count;
extern const uint8_t ui_sysicons[][32];
/* Draws icon `n` at integer scale `s` (1: 16 x 16), top-left at x, y. */
void ui_draw_sysicon(int n, int x, int y, int s, ui_color_t c);

#endif /* PDA_UI_FORM_MORE_H */
