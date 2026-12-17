/*
 * dbk_sub.h — calendar subscriptions (2026-12-17; docs/decisions.md "Calendar subscriptions").
 *
 * A subscription is a calendar on the web (an https:// or webcal:// address: holidays, a
 * team's or a school's calendar, sports fixtures) that Date Book shows beside its own events,
 * read only. Each one is downloaded to the card as it is (PDA/calendars/<id>.ics, an ordinary
 * iCalendar file Desktop or a PC can open) and read once by Date Book's own parser
 * (dbk_db_load_file) into a small file of the dates it falls on, from a month back to a year
 * ahead in the device's time zone (PDA/.cache/calendars/<id>.bin, a cache: deleted, it is made
 * again). The views read those (dbk_sub_load, dbk_sub_day); the user's datebook.ics never
 * holds a subscribed event.
 *
 * The list: PDA/calendars/subscriptions.json
 *   {"calendars": [{"id": 1, "name": "Holidays", "url": "https://...", "every": 24,
 *                   "shown": true, "updated": <UTC seconds of the last download>}]}
 * "every": hours between downloads (0: only when asked). Unknown keys are dropped.
 */
#ifndef PDA_APP_DBK_SUB_H
#define PDA_APP_DBK_SUB_H

#include <stdbool.h>
#include <stdint.h>

#define DBK_SUB_DIR       "/sd/PDA/calendars"
#define DBK_SUB_LIST      DBK_SUB_DIR "/subscriptions.json"
#define DBK_SUB_CACHE_DIR "/sd/PDA/.cache/calendars"
#define DBK_SUB_MAX       8
#define DBK_SUB_NAME_MAX  32
#define DBK_SUB_URL_MAX   512
#define DBK_SUB_BACK      31   /* days before today the dates file covers */
#define DBK_SUB_AHEAD     400  /* and after */
#define DBK_SUB_OCC_MAX   6000 /* dates one calendar may have in that time */
#define DBK_SUB_NOTE_MAX  600  /* longer descriptions are cut in the dates file */
#define DBK_SUB_FILE_MAX  (4 * 1024 * 1024) /* the largest calendar downloaded */

typedef struct {
    uint8_t id; /* its files' number, 1.. */
    bool shown;
    int16_t every; /* hours between downloads, 0 = only when asked */
    int64_t updated;
    char name[DBK_SUB_NAME_MAX];
    char url[DBK_SUB_URL_MAX];
} dbk_sub_t;

/* ---- The list ---- */
int dbk_sub_list(dbk_sub_t *out, int max); /* how many */
int dbk_sub_save(const dbk_sub_t *subs, int n); /* 0 or an error */
/* "webcal://x" -> "https://x"; false if not http(s):// or webcal(s):// or too long. */
bool dbk_sub_url(const char *in, char *out, int cap);
void dbk_sub_ics_path(int id, char *out, int cap);
void dbk_sub_cache_path(int id, char *out, int cap);
/* The calendar's own name (X-WR-CALNAME) from its downloaded file into out; false if none. */
bool dbk_sub_file_name(int id, char *out, int cap);
/* Deletes its files. */
void dbk_sub_forget(int id);
/* Due for a download at `now` (UTC seconds). */
bool dbk_sub_due(const dbk_sub_t *s, int64_t now);

/* ---- The dates file ---- */
/* Reads the subscription's .ics with Date Book's parser and writes its dates file. Uses the
 * Date Book store (dbk_db): call dbk_db_load() after it. Takes app heap memory itself
 * (released). Returns the number of dates, or < 0: HAL_FS_E* or -1 (not a calendar). */
int dbk_sub_compile(int id);
/* The dates file is missing, made for another time zone, or a month old. */
bool dbk_sub_stale(int id);
/* Makes again the shown subscriptions' stale dates files (no download). True if any. Uses
 * the Date Book store, as dbk_sub_compile. */
bool dbk_sub_compile_stale(void);

/* ---- What the views read (after dbk_sub_load, from the app heap) ---- */
typedef struct {
    int32_t day;   /* local date */
    int16_t start; /* local minutes, or DBK_UNTIMED */
    int16_t end;   /* minutes after the start's midnight (may pass 24:00); = start if none */
    uint32_t ev;   /* the event in its calendar (for its texts) */
} dbk_sub_occ_t;

/* Loads the shown subscriptions' dates files (call before dbk_db_init, which takes the rest
 * of the heap). Returns how many dates in all. */
int dbk_sub_load(void);
/* Dates on local `day`: references (cal << 16 | i) into out, untimed first, then by start. */
int dbk_sub_day(int32_t day, uint32_t *out, int cap);
const dbk_sub_occ_t *dbk_sub_get(uint32_t ref);
const char *dbk_sub_summary(uint32_t ref);
const char *dbk_sub_note(uint32_t ref);
const char *dbk_sub_cal_name(uint32_t ref);

#endif
