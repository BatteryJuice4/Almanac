/*
 * timeline.h — a day's timeline (pda.h revision 56): hours down the left, items as blocks
 * across the rest, side by side where they overlap. Dragging an empty part scrolls it; tapping
 * an empty time or an item tells the owner; with UI_TL_MOVE an item can be dragged to another
 * time, or its bottom edge to another end, a step at a time.
 *
 * It is a UI_GADGET whose data is the timeline's `gadget` (its first member). Pen up posts
 * EVT_CTL_SELECT with ctl.id = the widget, ctl.value = (item + 1) | (what << 8) (item -1: an
 * empty time), ctl.col = the minute; also kept in `what`, `news_item`, `news_min`.
 */
#ifndef UI_TIMELINE_H
#define UI_TIMELINE_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

#define UI_TL_MAX 64   /* items */
#define UI_TL_TITLE 48 /* bytes with the 0 */

enum { UI_TL_NOW = 1, UI_TL_MOVE = 2 };     /* timeline flags */
enum { UI_TL_MARK = 1, UI_TL_FIXED = 2 };   /* item flags */
enum { UI_TL_TAPPED, UI_TL_CHOSEN, UI_TL_MOVED, UI_TL_RESIZED }; /* what happened */

typedef struct {
    int16_t start, end; /* minutes from midnight, 0..1440, end > start */
    uint8_t flags;      /* UI_TL_MARK, UI_TL_FIXED */
    char title[UI_TL_TITLE];
} ui_tl_item_t;

typedef struct {
    ui_gadget_t gadget; /* first: the widget's data points here */
    ui_tl_item_t *items; /* room for UI_TL_MAX, the owner's memory */
    int16_t n;
    int8_t first_hour, last_hour; /* shown: first_hour:00 to last_hour:00 */
    int16_t step;                 /* minutes that taps and drags round to */
    uint8_t flags;                /* UI_TL_NOW, UI_TL_MOVE */
    int16_t now_min;              /* the line's minute (UI_TL_NOW), -1 none */
    int16_t top;                  /* pixels scrolled */
    int16_t chosen;               /* item, -1 none */
    /* the pen */
    uint8_t mode;
    int16_t item, py, top0, m0, d_start, d_end;
    bool far;
    /* a phone's keys: on this item, or (-1) on the empty time at k_min; k_min -1: not yet used */
    int16_t k_item, k_min;
    /* what the last pen up did */
    uint8_t what;
    int16_t news_item, news_min;
} ui_timeline_t;

void ui_timeline_init(ui_timeline_t *t, ui_tl_item_t *items, int first_hour, int last_hour,
                      int step, int flags);
int ui_timeline_hour_h(void); /* pixels an hour */
/* Scrolls so that `minute` is at the top (as far as it goes). */
void ui_timeline_scroll_to(ui_timeline_t *t, const ui_widget_t *w, int minute);
/* Scrolls just enough to show the item. */
void ui_timeline_reveal(ui_timeline_t *t, const ui_widget_t *w, int item);

#endif
