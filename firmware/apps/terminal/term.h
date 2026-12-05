/* term.h — the Terminal app (docs/terminal.md). */
#ifndef PDA_APPS_TERM_H
#define PDA_APPS_TERM_H

#include <stdbool.h>

#include "os/os.h"

extern const os_app_t terminal_app;

/* For simulator scripts: whether the live screen shows `text` on one of its rows. */
bool term_screen_has(const char *text);

#endif
