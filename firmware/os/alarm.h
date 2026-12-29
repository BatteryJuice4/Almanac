/*
 * alarm.h — system alarms. Each owner (the Clock, its timers, the Date Book, card apps'
 * reminders) has one slot
 * holding its next alarm time. The OS wakes for the earliest slot (its own timeout while
 * awake, the RTC alarm while asleep), then shows an alert whatever app is running,
 * plays its sound (alarm_set_sound()), and offers Snooze (as long as the user chose in Settings) and Later...
 * (how long, this once). After the alert the owner's `fired`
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
    ALARM_TIMER, /* the Clock's timers and focus timer: titled "Timer", no Snooze */
    ALARM_APP,   /* card apps' reminders (os/remind.h): titled with the app's name */
    ALARM_SLOTS
} alarm_slot_t;

#define ALARM_LABEL_MAX 40

/* How long Snooze waits: the setting "alarm.snooze", in minutes. */
int alarm_snooze_min(void);
/* Asks for a time to wait, `sel` minutes marked: the minutes, or 0 for Cancel. */
int alarm_choose_snooze(const char *title, int sel);
/* "5 minutes", "1 hour" */
void alarm_snooze_name(int min, char *out, int cap);

/* Arms `slot` for `when` (hal_rtc_get() seconds); when < 0 disarms it. `fired` may be
 * NULL. The label is copied; the alert shows it with the alarm time below, or, if it
 * contains a newline, shows it as the whole message. */
void alarm_set(alarm_slot_t slot, int64_t when, const char *label, void (*fired)(void));
int64_t alarm_get(alarm_slot_t slot); /* -1 if disarmed */
/* The sound the slot's alarm rings with (os/alertsnd.h spec, "" = the system's alarm sound),
 * and whether it wakes to the radio instead (os/radio.h radio_wake(); its sound if that
 * fails). alarm_set() clears both, so an owner sets them after each alarm_set(). They are kept
 * through turning off in settings ("alarm.soundN", "alarm.radioN": alarm_keep() has no room),
 * so a snooze, or the alarm that wakes the device, rings as it was set. */
void alarm_set_sound(alarm_slot_t slot, const char *spec);
void alarm_set_radio(alarm_slot_t slot, bool radio);

/* Turning off restarts the OS on waking (os.h), so the OS keeps every slot's time and
 * label across it (a snooze, or the alarm that wakes the device). alarm_restore() runs
 * after the owners have re-armed their slots and keeps their callbacks. */
typedef struct {
    int64_t when[ALARM_SLOTS];
    char label[ALARM_SLOTS][ALARM_LABEL_MAX];
} alarm_keep_t;
void alarm_keep(alarm_keep_t *out);
void alarm_restore(const alarm_keep_t *k);

/* For a slot rung for others (ALARM_APP): `name` gives the alert's title and writes into
 * `owner` the app whose notification list gets a reminder nobody answered. */
void alarm_set_namer(alarm_slot_t slot, const char *(*name)(char *owner, int cap));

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
