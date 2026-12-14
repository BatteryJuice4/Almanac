#ifndef PDA_APP_SETTINGS_H
#define PDA_APP_SETTINGS_H

#include "os/os.h"

extern const os_app_t settings_app;

/* The Find button finds settings too (apps.c). */
void settings_find_setup(void);

/* App Settings: the apps with a settings page; a tap opens one. */
void settings_apps_dialog(void);

#endif
