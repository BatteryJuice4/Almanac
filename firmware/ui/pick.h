/*
 * pick.h — modal date and time pickers. Each covers the app area with its own form,
 * runs until the user is done, and puts the screen back.
 */
#ifndef PDA_UI_PICK_H
#define PDA_UI_PICK_H

#include <stdbool.h>

/*
 * Date picker: year arrows, month buttons, and a month grid; tapping a day chooses it,
 * Today chooses today. In/out y/m/d. False if cancelled.
 */
bool ui_pick_date(const char *title, int *y, int *m, int *d);

/*
 * Time picker for a start and end (minutes after midnight). Hour and minute lists set
 * whichever of the two is selected; moving the start keeps the length. No Time sets
 * *start to -1 (untimed). In/out; on entry *start = -1 offers 9:00-10:00. False if
 * cancelled.
 */
bool ui_pick_time(const char *title, int *start, int *end);

#endif
