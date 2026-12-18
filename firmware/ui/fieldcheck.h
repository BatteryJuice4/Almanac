/*
 * fieldcheck.h — field checks (pda.h revision 60): what a field's text must be (needed, a number
 * in a range, a length, an email address) and how a problem looks: a solid underline, a "!" at
 * the field's right and a short message in the small font under it. The owner (pda_api.c)
 * decides when a field is checked and keeps the records.
 */
#ifndef UI_FIELDCHECK_H
#define UI_FIELDCHECK_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

enum {
    UI_CHECK_REQUIRED = 0x01,
    UI_CHECK_NUMBER = 0x02, /* a whole number from min to max */
    UI_CHECK_LENGTH = 0x04, /* min to max characters (when there is any text) */
    UI_CHECK_EMAIL = 0x08,
};
#define UI_CHECK_MSG 48

/* The problem with `text` (into msg, translated), or false if none. */
bool ui_check_text(const char *text, unsigned flags, int32_t min, int32_t max, char *msg,
                   int size);
/* The message's strip under a field (to the app area's right edge): where it is drawn. */
ui_rect_t ui_check_strip(const ui_widget_t *w);
/* Marks field `w` as having `msg` (drawn over the field and in its strip). */
void ui_check_draw(const ui_widget_t *w, const char *msg);

#endif
