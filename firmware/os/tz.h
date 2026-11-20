/*
 * tz.h — time zones. The RTC keeps UTC (hal_rtc_get()); everything shown to the user is
 * local time in the device's zone, chosen in Settings and saved as "clock.tz" (an IANA
 * name from the built-in table). Without a choice the device runs on UTC and calendar
 * events it writes have no zone (floating times, like a classic PDA).
 *
 * A zone is one rule in the POSIX TZ form: standard offset, and optionally a daylight
 * offset with yearly start and end changes ("CET-1CEST,M3.5.0,M10.5.0/3"). That covers
 * every zone today; past rule changes are not kept.
 */
#ifndef PDA_OS_TZ_H
#define PDA_OS_TZ_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int8_t month;   /* 1..12 */
    int8_t week;    /* 1..4, 5 = last */
    int8_t wday;    /* 0 = Sunday */
    int8_t after;   /* if > 0: the first `wday` on or after this day of the month instead */
    int16_t minute; /* local time of the change, before it (may be < 0 or >= 24 h) */
} tz_change_t;

typedef struct {
    int16_t std, dst; /* minutes east of UTC */
    bool has_dst;
    tz_change_t to_dst, to_std;
} tz_rule_t;

/* "EST5EDT,M3.2.0,M11.1.0", "<+0545>-5:45", "IST-1GMT0,M10.5.0,M3.5.0/1". */
bool tz_parse_posix(const char *s, tz_rule_t *r);
/* Writes the POSIX form of a rule (inverse of tz_parse_posix, names "STD"/"DST"). */
void tz_format_posix(const tz_rule_t *r, char *out, int cap);

/* Offset in minutes east of UTC at a UTC time. */
int tz_offset(const tz_rule_t *r, int64_t utc);
int64_t tz_rule_local(const tz_rule_t *r, int64_t utc);
/* Local wall time to UTC. In the hour skipped in spring the time is read as standard
 * time (it lands after the change); in the hour repeated in autumn, the first one. */
int64_t tz_rule_utc(const tz_rule_t *r, int64_t local);

/* Built-in zones, west to east. */
typedef struct {
    const char *id;   /* IANA name, "America/New_York" */
    const char *name; /* shown in Settings, "New York" */
    const char *posix;
} tz_zone_t;

extern const tz_zone_t tz_zones[];
extern const int tz_zone_count;
/* Index of an IANA name (also a few aliases), or -1. */
int tz_find(const char *id);

/* ---- The device's zone ----------------------------------------------------------------- */

/* Reads "clock.tz" (after cfg_load()). */
void tz_init(void);
/* Zone index in tz_zones (0 = UTC). */
int tz_device_index(void);
/* True if the user chose a zone (events get one when written). */
bool tz_device_chosen(void);
/* Sets and saves the zone; the caller re-arms alarms (alarm_rearm_all()). */
void tz_set_device(int index);
const tz_rule_t *tz_device(void);

/* Local time now, and conversions with the device's zone. */
int64_t tz_now(void);
int64_t tz_local(int64_t utc);
int64_t tz_utc(int64_t local);

/* "UTC-5", "UTC+5:30". */
void tz_format_offset(int minutes, char *out, int cap);

#endif /* PDA_OS_TZ_H */
