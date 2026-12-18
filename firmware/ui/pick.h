/*
 * pick.h — modal date and time pickers. Each covers the app area with its own form,
 * runs until the user is done, and puts the screen back.
 */
#ifndef PDA_UI_PICK_H
#define PDA_UI_PICK_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Date picker: year arrows, month buttons, and a month grid; tapping a day chooses it,
 * Today chooses today. In/out y/m/d. False if cancelled.
 */
bool ui_pick_date(const char *title, int *y, int *m, int *d);

/*
 * Date range picker (pda.h revision 62): a month grid with arrows, the first and last day as
 * two buttons choosing which one the next tap sets; a tap on the first day goes on to the last,
 * a tap before the first day moves it; the days between drawn as a band, how many days at the
 * bottom. Day numbers (dt_days_from_civil), in/out; *last < *first on entry is taken as one day.
 * max_days (0: any) limits the length. False if cancelled.
 */
bool ui_pick_date_range(const char *title, int32_t *first, int32_t *last, int max_days);

/*
 * Time picker for a start and end (minutes after midnight). Hour and minute lists set
 * whichever of the two is selected; moving the start keeps the length. No Time sets
 * *start to -1 (untimed). In/out; on entry *start = -1 offers 9:00-10:00. False if
 * cancelled.
 */
bool ui_pick_time(const char *title, int *start, int *end);

/*
 * The same picker for one time (minutes after midnight): no end time; No Time (which sets
 * *t to -1) only if allow_none. On entry *t < 0 offers 9:00. False if cancelled.
 */
bool ui_pick_time_one(const char *title, int *t, bool allow_none);

/*
 * Duration picker (pda.h revision 26): hours, minutes and (with_seconds) seconds on
 * wheels, a few quick choices, OK and Cancel. In/out *secs (0 .. 99:59:59); without
 * seconds the seconds are dropped. False if cancelled.
 */
bool ui_pick_duration(const char *title, int32_t *secs, bool with_seconds);

/* A duration as words: "1 h 30 min", "45 min", "2 min 30 s", "0 min" ("0 s" with
 * seconds). */
void ui_duration_text(int32_t secs, bool with_seconds, char *out, int cap);

#endif
