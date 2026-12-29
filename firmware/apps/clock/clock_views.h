/*
 * clock_views.h — the Clock's other views: Timers (and the timer editor), Stopwatch and
 * Focus (clock_views.c). The Clock (clock.c) switches between them with a bar of push
 * buttons in the title row that every view carries.
 */
#ifndef PDA_APPS_CLOCK_VIEWS_H
#define PDA_APPS_CLOCK_VIEWS_H

#include <stdbool.h>

#include "os/evt.h"
#include "ui/form.h"

enum { CLOCK_VIEW_CLOCK, CLOCK_VIEW_TIMERS, CLOCK_VIEW_WATCH, CLOCK_VIEW_FOCUS, CLOCK_VIEWS };

/* The bar's push buttons: ids CLOCK_BAR_ID .. + 3, one group. */
#define CLOCK_BAR_ID 90
#define CLOCK_BAR_WIDGETS                                                                    \
    {CLOCK_BAR_ID + 0, UI_PUSH, 0, {0, 1, 0, 14}, "Clock", NULL, 9, NULL, UI_A_RIGHT,          \
     UI_S_PUSH_SEGMENT},                                                                     \
        {CLOCK_BAR_ID + 1, UI_PUSH, 0, {0, 1, 0, 14}, "Timers", NULL, 9, NULL, UI_A_RIGHT,     \
         UI_S_PUSH_SEGMENT},                                                                 \
        {CLOCK_BAR_ID + 2, UI_PUSH, 0, {0, 1, 0, 14}, "Watch", NULL, 9, NULL, UI_A_RIGHT,      \
         UI_S_PUSH_SEGMENT},                                                                 \
        {CLOCK_BAR_ID + 3, UI_PUSH, 0, {0, 1, 0, 14}, "Focus", NULL, 9, NULL, UI_A_RIGHT,      \
         UI_S_PUSH_SEGMENT}

/* The Options menu every Clock view has (clock.c handles its commands). */
enum { CLOCK_CMD_TIMER_SOUND = 80, CLOCK_CMD_ALARM_SOUND };
extern const ui_menubar_t clock_menubar;
void clock_menu(uint16_t cmd);

/* Places the bar (right-aligned on a 240-pixel form) and turns on view `v`'s button. */
void clock_bar_setup(ui_form_t *f, int v);
/* Clock (clock.c): shows view v. */
void clock_show_view(int v);

/* Shows a view (CLOCK_VIEW_TIMERS .. FOCUS) and returns its form. */
ui_form_t *cview_show(int v);
/* An event for the view on screen (after the form had it). */
void cview_handle(const evt_t *e);
/* The form on screen among them (a view or the timer editor). */
ui_form_t *cview_form(void);

#endif
