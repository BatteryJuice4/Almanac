/*
 * find.h — the Find soft button: searches every app that registers a source.
 *
 * Find asks for a word over the open app (ui_prompt); on OK that app stops (and saves),
 * and the Find screen (apps/find) runs each source's search with the app heap free,
 * lists the matches by app, and opens the one the user taps.
 */
#ifndef PDA_OS_FIND_H
#define PDA_OS_FIND_H

#include <stdbool.h>

#include "os/os.h"

#define FIND_SCAN_BUF (16 * 1024) /* a good size for find_scan_open()'s buffer */

#define FIND_SOURCES  8
#define FIND_TEXT_MAX 32

/* Reports one match: `label` is what the list shows, `ref` what open() gets back.
 * Returns false when no more matches are wanted. */
typedef bool (*find_hit_fn)(void *ctx, const char *label, int ref);

typedef struct {
    const char *heading; /* "Memos" */
    const os_app_t *app;
    /* Loads its data (app heap: Find releases it afterwards) and reports every record
     * that contains `text` (find_match). */
    void (*search)(const char *text, find_hit_fn hit, void *ctx);
    /* Remembers the record; `app` shows it when it starts next (Find switches to it). */
    void (*open)(int ref);
} find_source_t;

void find_register(const find_source_t *src);
int find_source_count(void);
const find_source_t *find_source(int i);

/* Substring test, case and accents ignored (ui_str_find). */
bool find_match(const char *haystack, const char *needle);

/* Which records of a vCard or iCalendar file are worth reading for `text`: looks at the
 * file's own lines, many records at a time, so a search parses only the few that may match.
 * When unsure (and whenever something is wrong) the answer is yes: find_match() on the
 * fields still decides. Ask in file order. */
typedef struct {
    int fd; /* -1: says yes to everything */
    const char *text;
    char *buf;
    int cap;
    uint32_t base; /* file offset of buf[0] */
    int len;
} find_scan_t;

/* `buf` (cap bytes, longer than most records; NULL is allowed) is used until it is closed. */
void find_scan_open(find_scan_t *f, const char *path, const char *text, char *buf, int cap);
/* May the record at these bytes of the file contain the text? */
bool find_scan(find_scan_t *f, uint32_t off, uint32_t len);
void find_scan_close(find_scan_t *f);

/* For a search of another kind: opens it without a text, and gives a record's own text,
 * its folded lines joined (until the next call). NULL: not known, so read the record. */
void find_scan_start(find_scan_t *f, const char *path, char *buf, int cap);
const char *find_scan_text(find_scan_t *f, uint32_t off, uint32_t len, int *n);

#endif
