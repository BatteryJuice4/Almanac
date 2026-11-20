/*
 * dbk_db.h — Date Book storage: FS_DATA_DIR/datebook.ics (iCalendar, RFC 5545).
 *
 * Each VEVENT becomes an event: date, start/end time or untimed, summary, note, alarm,
 * repeat rule and excluded dates. Events keep file order. Saving writes events nobody
 * changed back byte for byte, and keeps the lines of changed events that the device does
 * not use (LOCATION, ATTENDEE, X-...), and everything in the calendar that is not an
 * event (VTIMEZONE, VTODO, ...).
 *
 * Understood: DTSTART/DTEND as DATE or local/floating DATE-TIME (TZID is ignored: times
 * are taken as the device's local time; UTC "Z" times are shifted by the
 * "clock.utc_offset" setting, minutes east of UTC), DURATION, SUMMARY, DESCRIPTION, UID,
 * EXDATE, the first VALARM with a TRIGGER relative to the start, and RRULE with FREQ
 * DAILY/WEEKLY/MONTHLY/YEARLY, INTERVAL, UNTIL, COUNT, BYDAY (weekly: days; monthly:
 * one "2TU" / "-1FR"), and BYMONTHDAY/BYMONTH that repeat the start date. Another rule
 * is kept as it is, and the event shows on its first date only.
 *
 * A file that cannot be read, or does not fit in memory, is shown read-only and never
 * overwritten.
 */
#ifndef PDA_APP_DBK_DB_H
#define PDA_APP_DBK_DB_H

#include <stdbool.h>
#include <stdint.h>

#define DBK_FILE      "/flash/data/datebook.ics"
#define DBK_UNTIMED   (-1)
#define DBK_NO_ALARM  (-1)
#define DBK_FOREVER   INT32_MAX
#define DBK_NO_DAY    INT32_MIN
#define DBK_TEXT_MAX  256  /* summary */
#define DBK_NOTE_MAX  2000 /* longer notes are kept in the file but not shown */

enum { DBK_NONE, DBK_DAILY, DBK_WEEKLY, DBK_MONTHLY, DBK_YEARLY };

/* flags */
#define DBK_F_DIRTY  0x01 /* changed: written from the fields, not copied */
#define DBK_F_CUSTOM 0x02 /* RRULE not understood: first date only, rule kept as is */
#define DBK_F_NEWRULE 0x04 /* repeat set on the device: write our RRULE, not the old one */
#define DBK_F_LOCKED 0x08  /* text too long to edit here: shown cut, kept as it is */

typedef struct {
    int32_t day;   /* start date (dt_days_from_civil) */
    int32_t until; /* last date a repeat may start, or DBK_FOREVER */
    int16_t start; /* minutes after midnight, or DBK_UNTIMED */
    int16_t end;   /* minutes after midnight of `day` (may pass 24:00) */
    int16_t alarm; /* minutes before the start, or DBK_NO_ALARM */
    uint16_t span; /* untimed: days covered (1 = one day) */
    uint8_t freq;  /* DBK_NONE.. */
    uint8_t interval;
    uint8_t wdays; /* weekly: bit per weekday (bit 0 = Sunday); monthly by weekday: one bit */
    int8_t mweek;  /* monthly: 0 = by date, 1..5 = nth weekday, -1 = last weekday */
    uint8_t flags;
    uint16_t ex_i, ex_n; /* excluded dates */
    uint16_t x_i, x_n;   /* kept lines (byte ranges in the file) */
    uint32_t text;       /* strings: DBK_T_* */
    uint32_t raw_off, raw_len; /* the VEVENT in the file (len 0 = new) */
} dbk_event_t;

enum { DBK_T_UID, DBK_T_SUMMARY, DBK_T_NOTE, DBK_T_RRULE, DBK_T_COUNT };

/* Takes memory from the app heap (all that is free); call once in start(). */
bool dbk_db_init(void);
int dbk_db_load(void);
bool dbk_db_writable(void);
/* Writes the file and reloads it (events keep their indexes). 0 or HAL_FS_E*. */
int dbk_db_save(void);

int dbk_db_count(void);
dbk_event_t *dbk_db_get(int i);
const char *dbk_db_text(int i, int field);
/* Replaces summary and note (marks the event changed). False if memory is full. */
bool dbk_db_set_text(int i, const char *summary, const char *note);
/* Adds an event (fields from `e`; repeat, alarm, times). Returns its index or -1. */
int dbk_db_add(const dbk_event_t *e, const char *summary, const char *note);
void dbk_db_remove(int i);
/* Leaves one date out of a repeating event. */
bool dbk_db_exclude(int i, int32_t day);

/* Events on `day`, untimed first, then by start time. Returns how many (up to cap). */
int dbk_db_day(int32_t day, int16_t *out, int cap);

/* ---- Rules (also used without a loaded database) ---------------------------------------- */

/* Whether an occurrence starts on `day` (no span, no exclusions). */
bool dbk_starts_on(const dbk_event_t *e, int32_t day);
/* First start on or after `from`, ignoring exclusions; DBK_NO_DAY if none. */
int32_t dbk_next_start(const dbk_event_t *e, int32_t from);
/* Whether the event is on `day` (span and exclusions count). `ex` = the exclusion array. */
bool dbk_on_day(const dbk_event_t *e, const int32_t *ex, int32_t day);
/* Next alarm strictly after `now` (seconds), or -1. */
int64_t dbk_next_alarm(const dbk_event_t *e, const int32_t *ex, int64_t now);
/* Repeat text for the event form: "Every 2 weeks", "Custom", "None"... */
void dbk_rule_text(const dbk_event_t *e, char *out, int cap);

/*
 * Earliest alarm after `now` over the whole file, read straight from storage with a few
 * hundred bytes of static memory (no app heap), so the OS can arm the next alarm at boot
 * and after one rings, whatever app is running. Returns -1 if none; `label` gets the
 * alert text "Summary\n10:00 am" (the date for an untimed event; "+N" after the summary
 * when more alarms share that minute).
 */
int64_t dbk_scan_next_alarm(int64_t now, char *label, int cap);
/* Arms (or disarms) the Date Book's system alarm from the file. */
void dbk_arm_alarm(void);

#endif /* PDA_APP_DBK_DB_H */
