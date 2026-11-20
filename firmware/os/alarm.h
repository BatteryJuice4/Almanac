/*
 * alarm.h — system alarms. Each owner (the Clock app, later the Date Book) has one slot
 * holding its next alarm time. The OS wakes for the earliest slot (its own timeout while
 * awake, the RTC alarm while asleep), then shows an alert whatever app is running,
 * sounds the buzzer, and offers Snooze (5 minutes). After the alert the owner's `fired`
 * callback runs so it can schedule the next occurrence.
 *
 * Slots are RAM only: owners re-arm them from their saved settings at boot
 * (apps_setup()), so alarms survive a reboot or battery change.
 */
#ifndef PDA_OS_ALARM_H
#define PDA_OS_ALARM_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    ALARM_CLOCK,
    ALARM_DATEBOOK,
    ALARM_SLOTS
} alarm_slot_t;

#define ALARM_LABEL_MAX 40
#define ALARM_SNOOZE_S  (5 * 60)

/* Arms `slot` for `when` (hal_rtc_get() seconds); when < 0 disarms it. `fired` may be
 * NULL. The label is copied; the alert shows it with the alarm time below, or, if it
 * contains a newline, shows it as the whole message. */
void alarm_set(alarm_slot_t slot, int64_t when, const char *label, void (*fired)(void));
int64_t alarm_get(alarm_slot_t slot); /* -1 if disarmed */

/* Earliest armed alarm, or -1. */
int64_t alarm_next(void);

/* Called by the OS loop: shows every alarm that is due. Returns true if any fired. */
bool alarm_check(void);

/* Owners register how to re-arm their slot from saved data; the Clock calls
 * alarm_rearm_all() after the time is set, since every next occurrence moves. */
void alarm_set_rearm(alarm_slot_t slot, void (*rearm)(void));
void alarm_rearm_all(void);

/* Next local time-of-day `minute` (0..1439) strictly after `now` (both UTC seconds). */
int64_t alarm_next_daily(int64_t now, int minute);

#endif
