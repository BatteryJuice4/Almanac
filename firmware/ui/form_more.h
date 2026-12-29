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
extern const char *const ui_sysicon_names[];
/* The icon called `name` (its first n bytes; n < 0: all of it), or -1. */
int ui_sysicon_find(const char *name, int n);
/* Draws icon `n` at integer scale `s` (1: 16 x 16), top-left at x, y. */
void ui_draw_sysicon(int n, int x, int y, int s, ui_color_t c);

/* ---- pda.h revision 10 (Tier 3) ---- */

/* Progress styles gauge and dots. */
void ui_more_progress(const ui_widget_t *w);
/* A star slider (UI_S_SLIDER_STARS): draws it; the value the pen at x gives. */
void ui_more_stars(const ui_widget_t *w);
int ui_more_stars_value(const ui_widget_t *w, int x);

/* Lists with UI_S_LIST_GRID or UI_S_LIST_OUTLINE: what ui_list_draw_rows, ui_list_row_at
 * and ui_list_scroll do for them. An outline's fold arrow under the pen comes back as
 * UI_MORE_FOLD(item). */
#define UI_MORE_FOLD(i)      (-1000 - (i))
#define UI_MORE_IS_FOLD(r)   ((r) <= -1000)
#define UI_MORE_FOLD_ITEM(r) (-1000 - (r))
bool ui_more_list(const ui_widget_t *w);
void ui_more_list_draw(ui_widget_t *w, int hilite);
int ui_more_list_row_at(const ui_widget_t *w, int x, int y);
void ui_more_list_scroll(ui_widget_t *w, int dir);
/* Its place in rows (a grid's rows of icons): first shown, shown, all, items in a row. */
void ui_more_list_metrics(const ui_widget_t *w, int *top, int *vis, int *total, int *unit);
/* Folds or opens an outline's parent item. */
void ui_more_fold(ui_widget_t *w, int item);

/* Tab rows styled as a toolbar or swatches: draw (`pressed` cell or -1), the cell at x. */
void ui_more_tabs(const ui_widget_t *w, int pressed);
int ui_more_tab_at(const ui_widget_t *w, int x);
/* Swatch i's pattern in mono (i 0..7): ink at x, y? */
bool ui_more_pattern(int i, int x, int y);

/* A hold button (UI_S_BUTTON_HOLD) held for `ticks` of UI_MORE_HOLD_TICKS. */
#define UI_MORE_HOLD_TICKS 10 /* of 100 ms */
void ui_more_hold(const ui_widget_t *w, int ticks);

/* A combo field's arrow: width at its right end. */
#define UI_MORE_COMBO_W 14
void ui_more_combo_frame(const ui_widget_t *w);

/* The ink pad: draw, and the pen (down starts a stroke). */
void ui_more_sketch_draw(const ui_widget_t *w);
void ui_more_sketch_pen(ui_widget_t *w, int x, int y, bool down);

#endif /* PDA_UI_FORM_MORE_H */
