/*
 * section.h — folding sections (pda.h revision 59): a heading row (a triangle, the title in bold,
 * a note at the right, a line under) that opens and closes the part of a form under it. The
 * owner (pda_api.c) hides the section's controls while it is closed and moves the controls under
 * it up by its body's height, so a long form in a scroll pane gets shorter.
 *
 * A UI_GADGET as tall as the heading, its data the `gadget` (its first member). A tap on it posts
 * EVT_CTL_SELECT with ctl.id = the widget; the owner opens or closes it.
 */
#ifndef UI_SECTION_H
#define UI_SECTION_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

#define UI_SECTION_NOTE 24

typedef struct {
    ui_gadget_t gadget; /* first: the widget's data points here */
    const char *title;  /* the owner's */
    char note[UI_SECTION_NOTE]; /* shown at the right, e.g. "3 chosen" */
    int16_t body_h;     /* the part under the heading while open */
    bool open, down, pressed;
    bool alone; /* opening it closes the other alone sections (the owner does) */
} ui_section_t;

void ui_section_init(ui_section_t *s, const char *title, int body_h, bool open);
int ui_section_head_h(void); /* the heading's height */

#endif
