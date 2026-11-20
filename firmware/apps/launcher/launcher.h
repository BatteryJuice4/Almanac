#ifndef PDA_APP_LAUNCHER_H
#define PDA_APP_LAUNCHER_H

#include "os/os.h"

/* The home screen: an icon grid of every app that is not OS_APP_HIDDEN. */
extern const os_app_t launcher_app;

/* Formats a wall-clock time as "h:mm am" (no leading zero). */
void launcher_format_time(int64_t secs, char *out, int size);

/* App menu dialogs (launcher_pkg.c). True if the installed apps changed. */
bool launcher_install_from_card(void);
bool launcher_delete_app(void);

#endif
