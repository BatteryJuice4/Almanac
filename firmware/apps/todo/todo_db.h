/*
 * todo_db.h — To Do List storage: FS_DATA_DIR/todo.json, an array of items:
 *
 *   [
 *     {"id": "5f0c...-...", "text": "Order display samples", "done": false, "priority": 1,
 *      "due": "2026-11-20", "changed": "2026-11-24T15:30:00Z"},
 *     {"id": "77ab...-...", "text": "Ask for the 4.4\" one", "done": false, "priority": 1,
 *      "parent": "5f0c...-..."}
 *   ]
 *
 * "priority" is 1 (highest) to 5; "due", "private" and "changed" are optional. "id" is the
 * item's stable ID (os/recid.h): items without one (older files) get one, written on the
 * next save; a received item whose ID is already in the list gets a new one. "changed"
 * is when it was last changed (UTC), set on save for items whose contents changed.
 * "repeat" is an iCalendar rule (RRULE): "FREQ=WEEKLY;INTERVAL=2", "FREQ=DAILY;INTERVAL=3".
 * Ticking such an item off leaves a done copy of it (a new item, without the rule) and
 * moves the item itself, with its ID, to its next date (todo_db_tick). A rule this device
 * cannot read is kept as it is. A done item that still has a rule, ticked by a program
 * that does not know this, is treated the same when the list is opened (todo_db_roll).
 * "contact" is the person it is with, {"id": "<vCard UID>", "name": "Ada Okafor"}
 * (apps/address/people.h).
 * "parent" is the ID of the item it is a sub-item of (one level: a sub-item has none of its
 * own). A sub-item whose parent is not in the list is shown as an item of its own. Ticking an
 * item off ticks its sub-items too; when it repeats instead, they are unticked for the next
 * time (todo_db_tick). Deleting completed items leaves no sub-item pointing at one gone.
 * Other keys are ignored and are not written back. The list is kept sorted by priority,
 * then due date (undated last), and otherwise keeps file order.
 *
 * If the file cannot be parsed, the list loads empty and todo_db_writable() is false:
 * saving is refused so a hand-edited file with a typo is never overwritten.
 */
#ifndef PDA_APP_TODO_DB_H
#define PDA_APP_TODO_DB_H

#include <stdbool.h>
#include <stdint.h>

#include "apps/address/people.h"
#include "os/recid.h"

#define TODO_FILE     "/sd/PDA/todo.json"
#define TODO_MAX      1000
#define TODO_TEXT_MAX 96
#define TODO_NO_DUE   INT32_MIN
#define TODO_REP_MAX  72 /* a longer rule is not kept */
#define TODO_LINE_MAX ((TODO_TEXT_MAX + PERSON_TEXT) * 6 + 320) /* one item, all escaped */

typedef struct {
    char id[RECID_MAX]; /* stable ID; "" until todo_db_add() or loading gives one */
    int64_t changed;    /* UTC seconds of the last change, 0 = unknown */
    uint32_t sum;       /* contents' checksum when loaded (0 = new): has it changed? */
    char text[TODO_TEXT_MAX];
    bool done;
    uint8_t priority; /* 1..5 */
    int32_t due;      /* dt_days_from_civil(), or TODO_NO_DUE */
    bool priv;        /* "private": true (os/priv.h) */
    char repeat[TODO_REP_MAX]; /* the rule, "" = none */
    char who[PERSON_TEXT + 1]; /* the person it is with (a people.h list of one), or "" */
    char parent[RECID_MAX];    /* the item it is a sub-item of, or "" */
    bool folded;               /* its sub-items not shown (not saved) */
    bool shut;          /* private and sealed (os/seal.h), the key not unlocked: its text
                           reads "", it is view only and written back as it was read */
    uint32_t raw_at;    /* shut: its object as read, in the db's pool (+1; 0 = none) */
    uint16_t raw_len;
} todo_t;

/* Takes the list's memory from the app heap; call once in the app's start(). */
bool todo_db_init(void);
int todo_db_load(void);
bool todo_db_writable(void);
int todo_db_save(void);
int todo_db_count(void);
todo_t *todo_db_get(int i);
/* Inserts (sorted). Gives it a new ID if it has none or one already in the list. Returns
 * the new index, or -1 if the list is full. */
int todo_db_add(const todo_t *t);
void todo_db_remove(int i);
/* Re-sorts after an edit; returns the item's new index. */
int todo_db_resort(int i);
/* Encryption turned on or off (os/seal.h): -1 if a private item is shut, else 0 (then
 * todo_db_save writes them all sealed or open). */
int todo_db_reseal(void);
/* Removes completed items; returns how many. */
int todo_db_purge_done(void);
/* The item with this ID, or -1. */
int todo_db_find(const char *id);
/* Item i's sub-items: how many, and *done of them ticked (may be NULL). */
int todo_db_children(int i, int *done);

/* Ticks item i off on day `today`. Without a rule, or past its last date, it is just done.
 * With one: see "repeat" above. Returns the index of the item that repeats, or of the one
 * done. Fixed dates ("every week") go on from its date, to the first one not before today;
 * "every 3 days" counts from the day it was done. */
int todo_db_tick(int i, int32_t today);
/* Takes the last todo_db_tick() back if item i is the copy it left: the item has its old
 * date again and the copy is gone. Its index, or -1 (then just clear `done`). */
int todo_db_untick(int i);
/* Ticks every done item that still has a rule. Returns how many (save then). */
int todo_db_roll(int32_t today);

/* The rules the device can make: every n days, weeks, months or years. */
enum { TODO_REP_NONE, TODO_REP_DAY, TODO_REP_WEEK, TODO_REP_MONTH, TODO_REP_YEAR };
void todo_rep_make(int unit, int n, int32_t due, char *out, int cap);
/* False: another rule ("the first Monday"), which only another program can edit. */
bool todo_rep_read(const char *rule, int *unit, int *n);
/* "Every 3 days", "Every month", "Custom: monthly", "Never". */
void todo_rep_text(const char *rule, char *out, int cap);

/* Beaming: one item as a JSON object (as in the file). Returns the length, or -1. */
int todo_db_format(const todo_t *t, char *out, int cap);
/* Parses one received item. False if it is not an item with text. A sealed item whose key is
 * not unlocked (Almanac Desktop syncing a card) is accepted and kept as read in the loaded
 * list's pool, so todo_db_add() writes it back as it is. */
bool todo_db_parse(const char *text, int len, todo_t *out);

#endif
