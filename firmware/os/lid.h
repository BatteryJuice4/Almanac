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

/* E-paper (hal_lid_kind): partial updates leave faint ghosts, so every LID_REFRESH_EVERY of them,
 * and each time the phone closes, the picture goes up with a full refresh instead. */
#define LID_REFRESH_EVERY 60 /* the minute's clock: about once an hour */

/* The lid screen's front light (hal_lid_light_present), setting lid.light: 0 off, 1 at night
 * (LID_NIGHT_FROM to LID_NIGHT_TO by the clock), 2 always. It comes on with a ringing call and
 * while lid_show() shows the screen, and goes off with them. lid_light_pct(): as it is now. */
#define LID_LIGHT_PCT  60
#define LID_NIGHT_FROM 19
#define LID_NIGHT_TO   7
int lid_light_pct(void);
/* The setting allows the light now (there is one, closed, and Always or at night). */
bool lid_light_allowed(void);

/* The battery is empty and the phone turns itself off: a flat battery and "Please charge" on the lid
 * screen, with a full refresh. E-paper keeps it there with no power; a memory LCD goes blank. */
void lid_flat_battery(void);

#endif
