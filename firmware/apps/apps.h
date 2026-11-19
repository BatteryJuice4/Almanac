/*
 * apps.h — the built-in app registry (launcher order).
 */
#ifndef PDA_APPS_APPS_H
#define PDA_APPS_APPS_H

#include "os/os.h"

extern const os_app_t *const apps_builtin[];
extern const int apps_builtin_count;

/* Sets the launcher as home and binds the app buttons and the Calc soft button. */
void apps_setup(void);

/* Returns NULL if no app has this name. */
const os_app_t *apps_find(const char *name);

#endif /* PDA_APPS_APPS_H */
