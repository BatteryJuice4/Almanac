/*
 * app_perm.h — what a card app may do only with the user's word: its manifest says it may
 * ask ("tracks": true), the user is asked the first time, and the answer is kept in a small
 * file of `id 1|0` lines (os/appnet.h's key files); the app's Info changes it.
 */
#ifndef PDA_OS_APP_PERM_H
#define PDA_OS_APP_PERM_H

#include <stdbool.h>

#include "os/pkg.h"

typedef struct {
    const char *key;                       /* the manifest's, for the log */
    const char *file;                      /* the answers */
    const char *title;                     /* the question's title */
    const char *question;                  /* with one %s, the app's name */
    bool (*asks)(const pkg_info_t *info); /* the manifest's answer */
} app_perm_t;

/* The answer about app `id`: 1 allowed, 0 refused, -1 never asked. */
int app_perm_get(const app_perm_t *p, const char *id);
/* allowed: 1, 0, or -1 to ask again. */
void app_perm_set(const app_perm_t *p, const char *id, int allowed);
/* May the running app? Reads its manifest and asks the user the first time (never in the
 * background: then no). */
bool app_perm_allowed(const app_perm_t *p);
void app_perm_app_stopped(void);

#endif /* PDA_OS_APP_PERM_H */
