/*
 * clock_timer.h — the Clock's timers, stopwatch and focus timer (CLAUDE.md §7 item 10),
 * without any drawing, so they are tested on the PC (tests/unit/test_clock_timer.c).
 *
 * Named countdowns (up to CTIMER_MAX), a work/break focus timer and a stopwatch keep
 * going while the Clock is closed and the device is off: their end times are in UTC
 * seconds, one system alarm slot (ALARM_TIMER) wakes the device for the earliest, and the
 * whole state is kept in CTIMER_FILE. The stopwatch counts milliseconds while the OS runs
 * and whole seconds of the clock across turning off.
 */
#ifndef PDA_APPS_CLOCK_TIMER_H
#define PDA_APPS_CLOCK_TIMER_H

#include <stdbool.h>
#include <stdint.h>

#define CTIMER_FILE     "/flash/timers.json"
#define CTIMER_MAX      8
#define CTIMER_NAME_MAX 20
#define CTIMER_LAPS     20
#define CTIMER_LONGEST  (99 * 3600 + 59 * 60 + 59)

typedef struct {
    char name[CTIMER_NAME_MAX];
    int32_t secs; /* its length */
    int64_t end;  /* running: when it ends (UTC seconds); stopped: 0 */
    int32_t left; /* stopped: seconds left (= secs when reset) */
} ctimer_t;

typedef enum { FOCUS_OFF, FOCUS_WORK, FOCUS_BREAK } focus_phase_t;

typedef struct {
    ctimer_t t[CTIMER_MAX];
    int n;
    /* Focus: minutes of work and of break, the phase and when it ends, work rounds done. */
    int16_t work_min, break_min;
    uint8_t phase; /* focus_phase_t */
    int64_t phase_end;
    int16_t rounds;
    /* Stopwatch: time counted before the current run, and the run's start by both
     * clocks; laps as total times (ms), oldest first. */
    bool sw_on;
    int64_t sw_acc_ms;
    int64_t sw_rtc0;
    uint64_t sw_ms0;
    int sw_nlaps;
    int32_t sw_laps[CTIMER_LAPS];
} ctimer_state_t;

ctimer_state_t *ctimer(void);

/* At boot: loads CTIMER_FILE and arms the alarm. */
void ctimer_init(void);
void ctimer_save(void);
/* Arms ALARM_TIMER for the next thing to end (or disarms it). Call after any change. */
void ctimer_arm(void);

/* Seconds left on a timer at `now`. */
int32_t ctimer_left(const ctimer_t *t, int64_t now);
int ctimer_add(const char *name, int32_t secs); /* its index, -1 if full */
void ctimer_delete(int i);
void ctimer_start(int i, int64_t now);
void ctimer_pause(int i, int64_t now);
void ctimer_reset(int i);

void ctimer_focus_start(int64_t now);
void ctimer_focus_stop(void);
int32_t ctimer_focus_left(int64_t now);

int64_t ctimer_sw_ms(void);
void ctimer_sw_start(void);
void ctimer_sw_stop(void);
void ctimer_sw_lap(void);
void ctimer_sw_reset(void);

/* The pure part: the earliest end at or after nothing in particular (-1: none), and what
 * happens at `when`: finished timers are reset, the focus timer moves to its next phase.
 * `msg` gets the alert's text ("Tea is done\n3 min timer"). Returns how many ended. */
int64_t ctimer_next(const ctimer_state_t *s);
int ctimer_due(ctimer_state_t *s, int64_t when, char *msg, int cap);

/* "4:05", "1:02:03"; with tenths "0:12.3". */
void ctimer_format(int32_t secs, char *out, int cap);
void ctimer_format_ms(int64_t ms, char *out, int cap);

#endif
