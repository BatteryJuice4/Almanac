/*
 * steps.h — step-by-step pages (pda.h revision 58): a heading with the step's title, "2 of 4"
 * and a strip of the steps done, Back and Next buttons at the bottom (Next is Done on the last
 * step, greyed while the step is not ready). The controls on each step are the owner's: it shows
 * the current step's (pda_api.c, as for a tab row).
 *
 * A UI_GADGET whose data is the `gadget` (its first member). It draws only its heading and its
 * buttons, so the controls between stay. A tap on a button posts EVT_CTL_SELECT with ctl.id =
 * the widget and ctl.value = UI_STEPS_BACK or UI_STEPS_NEXT; the owner moves.
 */
#ifndef UI_STEPS_H
#define UI_STEPS_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

#define UI_STEPS_MAX 32
enum { UI_STEPS_BACK = 1, UI_STEPS_NEXT = 2 };

typedef struct {
    ui_gadget_t gadget; /* first: the widget's data points here */
    const char *const *titles; /* the owner's */
    int16_t count, cur;
    uint32_t not_ready; /* bit k: step k's Next (or Done) greyed */
    int8_t down, pressed; /* the button under the pen */
} ui_steps_t;

void ui_steps_init(ui_steps_t *s, const char *const *titles, int count);
/* Where the steps' controls go: under the heading, over the buttons. */
ui_rect_t ui_steps_body(const ui_widget_t *w);

#endif
