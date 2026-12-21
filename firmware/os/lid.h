/*
 * lid.h — a phone's small outer screen (hal_lid_info(); docs/phone.md): the time, the date, what
 * has come in (texts, mail, other news), the next alarm and the battery. It shows while the
 * phone is closed; the OS draws it again when something on it changes.
 */
#ifndef PDA_OS_LID_H
#define PDA_OS_LID_H

#include <stdbool.h>
#include <stdint.h>

/* Draws what changed (force: everything). Does nothing while the phone is open, or has no lid.
 * Settings (Settings ▸ Phone): lid.screen, the small screen on while closed (else blank, and shown
 * only while a call rings or for LID_SHOW_MS after lid_show()); lid.keywake, a side key shows it. */
#define LID_SHOW_MS 10000
void lid_tick(bool force);
int32_t lid_wait_ms(void); /* until it changes by itself (the minute, the end of a showing), -1: never */
bool lid_showing(void);    /* closed, and the small screen shows something */
void lid_show(void);       /* the small screen for LID_SHOW_MS, though it is set off */

#endif
