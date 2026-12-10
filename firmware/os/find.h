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

#endif
