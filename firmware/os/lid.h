/*
 * lid.h — a phone's small outer screen (hal_lid_info(); docs/phone.md): the time, the date, what
 * has come in (texts, mail, other news), the next alarm and the battery. It shows while the
 * phone is closed; the OS draws it again when something on it changes.
 */
#ifndef PDA_OS_LID_H
#define PDA_OS_LID_H

#include <stdbool.h>
#include <stdint.h>

/* Draws what changed (force: everything). Does nothing while the phone is open, or has no lid. */
void lid_tick(bool force);
int32_t lid_wait_ms(void); /* until it changes by itself (the minute), -1: not showing */

#endif
