/*
 * recid.h — stable record IDs and change times, for two-way sync (CLAUDE.md §8.4).
 *
 * Every contact (vCard UID), event (iCalendar UID) and to-do ("id") has an ID that
 * never changes once it is saved, and records changed on the device carry the time of
 * the change (vCard REV, iCalendar LAST-MODIFIED + DTSTAMP, to-do "changed"). Memos are
 * identified by file name and dated by the file's own time.
 *
 * New IDs are random UUIDs (version 4, RFC 9562), so two devices or a computer never
 * pick the same one. Change times are UTC. While the clock has not been set (no RTC
 * yet, time counting from 1970) no change time is written.
 */
#ifndef PDA_OS_RECID_H
#define PDA_OS_RECID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Longest ID kept (with its terminator). A longer one from a computer is replaced. */
#define RECID_MAX 64
#define RECID_LEN 36 /* a new ID: xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx */

/* A new random UUID, lowercase. cap >= RECID_LEN + 1. */
void recid_new(char *out, size_t cap);

/*
 * An ID that looks like a random UUID, made from a random `seed` (four hal_random()
 * words) and a number: the same pair always gives the same ID, and different numbers
 * with one seed never give the same ID. For records that have no ID yet, so it needs no
 * memory until it is written (the seed is kept with the database's index).
 */
void recid_from_seed(const uint32_t seed[4], uint32_t n, char *out, size_t cap);

/* The clock's time (UTC seconds), or 0 if it has not been set. */
int64_t recid_now(void);

/* UTC time in iCalendar / vCard basic form: 20261124T153000Z. False (and "") for 0. */
bool recid_format_basic(int64_t utc, char *out, size_t cap);
/* UTC time in ISO 8601 extended form (JSON): 2026-11-24T15:30:00Z. False for 0. */
bool recid_format_iso(int64_t utc, char *out, size_t cap);
/* Parses either form (a trailing Z is required: UTC only). 0 if it is not one. */
int64_t recid_parse_time(const char *s);

#endif
