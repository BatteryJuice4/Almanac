/*
 * remind.h — card apps' schedules (pda.h revision 44): reminders that ring while the app
 * is closed, and runs in the background while the device is off.
 *
 * Reminders: up to PDA_REMINDERS_MAX per app (revision 72; PDA_REMINDERS before), each a time and a short text. The earliest of
 * all apps' is armed in the alarm slot ALARM_APP, so it rings like the Clock's alarms
 * (title: the app's name; Snooze and Later...) and wakes the device from off. Then the app
 * gets PDA_EVT_REMINDER (value: the slot): at once if it is open, else the next time it
 * starts; a reminder nobody answered also goes into the notification list.
 *
 * Background runs: an app with "background": true in its manifest, and the user's yes
 * (asked once), asks to run every so many minutes (at least PDA_BACKGROUND_MIN). Runs
 * happen only while the device is off, in the background wakes of os/bgwake.h: the OS
 * starts the app with the screen dark (pda_launch_reason() == PDA_LAUNCH_BACKGROUND),
 * no dialogs open, and stops it after PDA_BACKGROUND_MS or when it calls pda_exit(). One app
 * at a time; a tap or a button wakes the device as usual.
 *
 * Kept in REMIND_FILE on the internal flash (the device restarts on every wake), a line
 * each: "r id slot when pending text" and "b id minutes last".
 */
#ifndef PDA_OS_REMIND_H
#define PDA_OS_REMIND_H

#include <stdbool.h>
#include <stdint.h>

#include "pda.h"

#define REMIND_FILE      "/flash/appsched.txt"
#define REMIND_PERM_FILE "/flash/bgperm.txt"
#define REMIND_MAX       1000       /* reminders of all apps together (in hal_sched_area()) */
#define BGAPP_MAX        16         /* apps that run in the background */

void remind_init(void); /* reads the file and arms the earliest (at start) */

/* The running card app's (pda_rt_id()). */
int remind_set(int slot, int64_t when, const char *text); /* when <= 0 clears */
int64_t remind_get(int slot);                             /* -1 for none */
int remind_background(int32_t minutes);                   /* 0 stops */

/* The OS's side. */
void remind_app_started(const char *id); /* posts its reminders that rang while it was closed */
void remind_forget_app(const char *id);  /* deleted */
const char *remind_ringing_app(void);    /* whose reminder is in ALARM_APP ("" for none) */
int remind_perm(const char *id);         /* the user's answer: 1, 0, -1 never asked */
void remind_set_perm(const char *id, int allowed);

/* Background runs (os.c's background wake). */
int64_t remind_bg_next(void);           /* when the earliest app is due (RTC s), -1 none */
bool remind_bg_net_due(void);           /* one due soon wants the network */
const char *remind_bg_take(int64_t by); /* the next app due by `by`, marked as run; NULL */

#endif /* PDA_OS_REMIND_H */
