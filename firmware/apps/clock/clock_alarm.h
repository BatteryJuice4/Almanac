/*
 * clock_alarm.h — the Clock's alarms (2026-12-29, user: up to 999), without any drawing, so they
 * are tested on the PC (tests/unit/test_clock_alarm.c).
 *
 * Each alarm has a time of day, on or off, the days it repeats on (or none: it rings once and
 * turns itself off), a label, a sound (os/alertsnd.h spec; "" = the Clock's alarm sound, the
 * setting "clock.alarm_sound", else the system's) and whether it wakes to the radio. They are
 * kept in CALARM_FILE, one alarm a line:
 *   {"alarms":[
 *   {"time":420,"on":true,"days":62,"label":"Work","sound":"rise","radio":false},
 *   {"time":540,"on":false,"days":0,"label":"","sound":"","radio":false}
 *   ]}
 * "time" is the minute of the day (local), "days" bit d is weekday d (0 = Sunday). The file
 * is read a line at a time when the next alarm is wanted, so the alarms take no memory while
 * the Clock is closed; one system alarm slot (ALARM_CLOCK) holds the next to ring. Alarms at
 * the same minute ring together, with the first one's sound.
 */
#ifndef PDA_APPS_CLOCK_ALARM_H
#define PDA_APPS_CLOCK_ALARM_H

#include <stdbool.h>
#include <stdint.h>

#include "os/alertsnd.h"

#define CALARM_FILE      "/flash/alarms.json"
#define CALARM_MAX       999
#define CALARM_LABEL_MAX 32
#define CALARM_EVERY_DAY 0x7f
#define CALARM_WEEKDAYS  0x3e /* Monday to Friday */
#define CALARM_WEEKENDS  0x41

typedef struct {
    int16_t minute; /* 0 .. 1439, local */
    uint8_t days;   /* bit d: weekday d (0 = Sunday); 0 = once */
    bool on;
    bool radio;
    char label[CALARM_LABEL_MAX];
    char sound[ALERTSND_SPEC]; /* "" = the Clock's alarm sound */
} calarm_t;

/* At boot: moves the old single alarm ("clock.alarm_on", "clock.alarm", "clock.radio") into
 * the file if there is no file yet, and arms the next alarm. */
void calarm_init(void);

/* Reads up to `cap` alarms into `out`; returns how many (0 without a file). */
int calarm_load(calarm_t *out, int cap);
/* Writes the list (n <= CALARM_MAX) and arms the next alarm. Returns false if it could not
 * be written. */
bool calarm_save(const calarm_t *a, int n);
/* Arms ALARM_CLOCK for the next alarm in the file (or disarms it). */
void calarm_arm(void);

/* The pure part: when alarm `a` rings next after `now` (UTC seconds), or -1 if it is off. */
int64_t calarm_next(const calarm_t *a, int64_t now);
/* A new alarm: 7:00 am, every day, on. */
void calarm_new(calarm_t *a);
/* "Every day", "Weekdays", "Weekends", "Once", or "Mon, Wed, Fri" (from the week's start). */
void calarm_days_text(uint8_t days, char *out, int cap);

/* The Clock's alarm sound ("" = the system's) and setting it (re-arms). */
const char *calarm_default_sound(void);
void calarm_set_default_sound(const char *spec);

#endif
