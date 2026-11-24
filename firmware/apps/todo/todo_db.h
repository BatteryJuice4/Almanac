/*
 * todo_db.h — To Do List storage: FS_DATA_DIR/todo.json, an array of items:
 *
 *   [
 *     {"id": "5f0c...-...", "text": "Order display samples", "done": false, "priority": 1,
 *      "due": "2026-11-20", "changed": "2026-11-24T15:30:00Z"}
 *   ]
 *
 * "priority" is 1 (highest) to 5; "due", "private" and "changed" are optional. "id" is the
 * item's stable ID (os/recid.h): items without one (older files) get one, written on the
 * next save; a received item whose ID is already in the list gets a new one. "changed"
 * is when it was last changed (UTC), set on save for items whose contents changed.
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

#include "os/recid.h"

#define TODO_FILE     "/sd/PDA/todo.json"
#define TODO_MAX      1000
#define TODO_TEXT_MAX 96
#define TODO_NO_DUE   INT32_MIN

typedef struct {
    char id[RECID_MAX]; /* stable ID; "" until todo_db_add() or loading gives one */
    int64_t changed;    /* UTC seconds of the last change, 0 = unknown */
    uint32_t sum;       /* contents' checksum when loaded (0 = new): has it changed? */
    char text[TODO_TEXT_MAX];
    bool done;
    uint8_t priority; /* 1..5 */
    int32_t due;      /* dt_days_from_civil(), or TODO_NO_DUE */
    bool priv;        /* "private": true (os/priv.h) */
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
/* Removes completed items; returns how many. */
int todo_db_purge_done(void);

/* Beaming: one item as a JSON object (as in the file). Returns the length, or -1. */
int todo_db_format(const todo_t *t, char *out, int cap);
/* Parses one received item. False if it is not an item with text. */
bool todo_db_parse(const char *text, int len, todo_t *out);

#endif
