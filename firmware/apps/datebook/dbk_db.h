/*
 * dbk_db.h — Date Book storage: FS_DATA_DIR/datebook.ics (iCalendar, RFC 5545).
 *
 * Each VEVENT becomes an event: date, start/end time or untimed, summary, note, alarm,
 * repeat rule and excluded dates. Events keep file order. Saving writes events nobody
 * changed back byte for byte, and keeps the lines of changed events that the device does
 * not use (LOCATION, ATTENDEE, X-...), and everything in the calendar that is not an
 * event (VTIMEZONE, VTODO, ...).
 *
 * Understood: DTSTART/DTEND as DATE or DATE-TIME (floating, UTC, or with a TZID from a
 * VTIMEZONE in the file or the built-in zone list), DURATION, SUMMARY, DESCRIPTION, UID,
 * CONTACT (plain ones, and ours with the contact's ID: apps/address/people.h), EXDATE, RDATE, RECURRENCE-ID (a moved date hides that date of the series), the first
 * VALARM with a TRIGGER relative to the start, and any RRULE (dbk_rule.c). Rules the
 * event form can make (every N days/weeks/months/years, weekly days, monthly "2TU") are
 * edited there; others are shown in full but kept as they are.
 *
 * Times: an event keeps its own zone. Each date is shown at its local time in the
 * device's zone (os/tz.h), so a 9:00 New York meeting shows at 15:00 in Paris. Floating
 * times and all-day events show at the same wall time in every zone. New timed events
 * get the device's zone if one is chosen in Settings (a VTIMEZONE is added for it).
 *
 * Memory: every event's dates, times, repeat rule and summary stay in memory (the views
 * need them all), but not its UID, note, RRULE text or the lines kept for saving: those
 * are read from the file when asked for (the last few events are cached). A changed
 * event's texts are held until it is saved. The index is also saved on the card
 * (os/dbindex.h, "datebook"), so the app opens without reading the whole file again.
 * Strings from dbk_db_text() other than the summary stay valid while no more than three
 * other events are read (and until the next load or save); copy them to keep them.
 *
 * A file that cannot be read, or does not fit in memory, is shown read-only and never
 * overwritten.
 */
#ifndef PDA_APP_DBK_DB_H
#define PDA_APP_DBK_DB_H

#include <stdbool.h>
#include <stdint.h>

#include "apps/address/people.h"
#include "apps/datebook/dbk_rule.h"

#define DBK_FILE     "/sd/PDA/datebook.ics"
#define DBK_UNTIMED  (-1)
#define DBK_NO_ALARM (-1)
#define DBK_FOREVER  INT32_MAX
#define DBK_NO_DAY   INT32_MIN
#define DBK_TEXT_MAX 256  /* summary */
#define DBK_NOTE_MAX 2000 /* longer notes are kept in the file but not shown */

enum { DBK_NONE, DBK_DAILY, DBK_WEEKLY, DBK_MONTHLY, DBK_YEARLY };

/* flags */
#define DBK_F_DIRTY   0x01 /* changed: written from the fields, not copied */
#define DBK_F_CUSTOM  0x02 /* RRULE the form cannot edit: `rule` (or first date only if NULL) */
#define DBK_F_NEWRULE 0x04 /* repeat set on the device: write our RRULE, not the old one */
#define DBK_F_LOCKED  0x08 /* text too long to edit here: shown cut, kept as it is */
#define DBK_F_MOVED   0x10 /* one date of a series, moved (RECURRENCE-ID) */
#define DBK_F_PRIVATE 0x20 /* CLASS:PRIVATE (or CONFIDENTIAL): os/priv.h */
#define DBK_F_NEWUID  0x40 /* had no UID: one is added when the event is copied */
#define DBK_F_LF      0x80 /* its BEGIN line ends in a bare LF (for that added line) */

/* zone */
#define DBK_ZONE_FLOAT 0 /* local wall time wherever the device is */
#define DBK_ZONE_UTC   1
/* 2.. = a TZID of the calendar */

typedef struct {
    int32_t day;   /* start date (dt_days_from_civil), in the event's zone */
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
    uint8_t zone;              /* DBK_ZONE_* */
    uint8_t hid_n, rd_n;       /* after the exclusions: dates moved by RECURRENCE-ID, RDATEs */
    uint8_t shut;              /* private and sealed (os/seal.h), the key not unlocked: its
                                  texts read "", it is view only and copied as it is */
    uint16_t begin_len;        /* length of its BEGIN:VEVENT line */
    uint16_t ex_n;
    uint32_t ex_i;             /* excluded dates (EXDATE), followed by the two lists above */
    const dbk_rule_t *rule;    /* DBK_F_CUSTOM: the rule (NULL = not understood) */
    uint32_t list;             /* the summary, kept in memory */
    uint32_t text;             /* changed or new event: strings DBK_T_*; else SP_NONE (read
                                  from the file when asked for) */
    uint32_t uid_hash;         /* of its UID, to find a series' moved dates quickly */
    uint32_t raw_off, raw_len; /* the VEVENT in the file (len 0 = new) */
} dbk_event_t;

enum {
    DBK_T_UID,
    DBK_T_SUMMARY,
    DBK_T_NOTE,
    DBK_T_RRULE,
    DBK_T_PEOPLE, /* who it is with: a people.h list, from its CONTACT lines */
    DBK_T_SOUND,  /* its alarm's sound (os/alertsnd.h spec; "" = Date Book's), from the
                     VALARM's X-ALMANAC-SOUND line (docs/alert-sounds.md, 2026-12-28) */
    DBK_T_COUNT
};

/* Takes memory from the app heap (all that is free); call once in start(). */
bool dbk_db_init(void);
int dbk_db_load(void);
/* Loads another calendar file instead (a subscription's copy, apps/datebook/dbk_sub.h): read
 * only, never indexed; the next dbk_db_load() goes back to datebook.ics. */
int dbk_db_load_file(const char *path);
bool dbk_db_writable(void);
/* Writes the file and reloads it (events keep their indexes). 0 or HAL_FS_E*. */
int dbk_db_save(void);

/* Encryption turned on or off (os/seal.h): every private event is to be written again,
 * sealed or open (then dbk_db_save). Returns how many, or -1 if one is shut. */
int dbk_db_reseal(void);
int dbk_db_count(void);
dbk_event_t *dbk_db_get(int i);
const char *dbk_db_text(int i, int field);
/* Replaces summary and note (marks the event changed). False if memory is full. */
bool dbk_db_set_text(int i, const char *summary, const char *note);
/* Replaces who it is with (the same). */
bool dbk_db_set_people(int i, const char *people);
/* Replaces its alarm's sound (the same). */
bool dbk_db_set_sound(int i, const char *sound);
/* Adds an event (fields from `e`; repeat, alarm, times). Returns its index or -1. */
int dbk_db_add(const dbk_event_t *e, const char *summary, const char *note);
/* Removes an event; for a repeating one, also its moved dates (same UID). A moved date
 * is left out of its series, so that the original date does not come back. */
void dbk_db_remove(int i);
/* The event with this UID (the series, not a moved date, if both), or -1. */
int dbk_db_find_uid(const char *uid);
/* Closes the file that event texts are read from (it stays open between reads). Call
 * when done reading: app stop, after a search. Loading, saving, importing close it. */
void dbk_db_close(void);

/* Beaming: event i as an iCalendar object (its VTIMEZONE, the event, and the moved dates
 * of its series), unchanged events byte for byte. Returns the length, or -1 if it does
 * not fit in cap. */
int dbk_db_export(int i, char *out, int cap);
/* The same for a copy kept elsewhere (Almanac Desktop's sync): sealed events whose key is not
 * unlocked are copied as stored, still sealed, where dbk_db_export leaves them out. */
int dbk_db_export_kept(int i, char *out, int cap);
/* The same into an open writer, whatever its size. False if it could not be read. */
struct fs_writer;
bool dbk_db_write(int i, struct fs_writer *w);
/* Adds a received calendar's events (and the VTIMEZONEs the file lacks) to the file,
 * before its END:VCALENDAR. An event whose UID is already in the file gets a new UID.
 * No database needed. The event's UID goes to uid_out. 0 or an error. */
int dbk_db_import(const char *text, int len, char *uid_out, int uid_cap);
/* Leaves out the date of a repeating event shown on local day `day`. */
bool dbk_db_exclude(int i, int32_t day);

/* Events on local `day`, untimed first, then by start time. Returns how many (up to cap);
 * `start` (may be NULL) gets each one's local start minute that day. Looks only at events
 * near that date (and every repeating one), from a list kept by date: after changing an
 * event's dates through dbk_db_get(), call dbk_db_set_text() (as the apps do) or
 * dbk_db_save() before listing days. */
int dbk_db_day(int32_t day, int16_t *out, int16_t *start, int cap);

/* Moves day/start/end between the event's zone and device local time (for the form). */
void dbk_to_local(dbk_event_t *e);
void dbk_from_local(dbk_event_t *e);
/* TZID of the event's zone ("" for floating / UTC). */
const char *dbk_zone_name(const dbk_event_t *e);

/* ---- Rules (also used without a loaded database) ---------------------------------------- */

/* Whether the rule starts an occurrence on `day` of the event's zone (no span, no
 * exclusions, no RDATE). */
bool dbk_starts_on(const dbk_event_t *e, int32_t day);
/* First start on or after `from`, ignoring exclusions and RDATEs; DBK_NO_DAY if none. */
int32_t dbk_next_start(const dbk_event_t *e, int32_t from);
/*
 * Whether the event is on local `day` (span, exclusions and RDATEs count; `ex` = the
 * date array). `start` gets the local start minute (DBK_UNTIMED for untimed) and `occ`
 * the occurrence's date in the event's zone. Either may be NULL.
 */
bool dbk_occurs(const dbk_event_t *e, const int32_t *ex, int32_t day, int16_t *start, int32_t *occ);
bool dbk_on_day(const dbk_event_t *e, const int32_t *ex, int32_t day);
/* Next alarm strictly after `now` (UTC seconds, like hal_rtc_get()), or -1. */
int64_t dbk_next_alarm(const dbk_event_t *e, const int32_t *ex, int64_t now);
/* Repeat text for the event form: "Every 2 weeks", "Custom", "None"... */
void dbk_rule_text(const dbk_event_t *e, char *out, int cap);

/*
 * Earliest alarm after `now` (UTC) over the whole file, read straight from storage with
 * about 2 KB of static memory (no app heap), so the OS can arm the next alarm at boot
 * and after one rings, whatever app is running. Returns -1 if none; `label` gets the
 * alert text "Summary\n10:00 am" (the date for an untimed event; "+N" after the summary
 * when more alarms share that minute).
 */
int64_t dbk_scan_next_alarm(int64_t now, char *label, int cap);
/* The sound the alarm found by the last dbk_scan_next_alarm() asks for: its event's
 * X-ALMANAC-SOUND, or "" (Date Book's choice, dbk_alarm_sound()). */
void dbk_scan_alarm_sound(char *out, int cap);
/* Date Book's alarm sound for events with none of their own (Preferences; setting
 * "datebook.alarm_sound", "" = the system's alarm sound). */
const char *dbk_alarm_sound(void);
void dbk_set_alarm_sound(const char *spec);
/* Arms (or disarms) the Date Book's system alarm from the file. */
void dbk_arm_alarm(void);

#endif /* PDA_APP_DBK_DB_H */
