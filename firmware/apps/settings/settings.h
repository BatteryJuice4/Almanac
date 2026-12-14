#ifndef PDA_APP_SETTINGS_H
#define PDA_APP_SETTINGS_H

#include "os/os.h"

extern const os_app_t settings_app;

/* The Find button finds settings too (apps.c). */
void settings_find_setup(void);

/* A page opened on its own (the launcher's quick buttons), and a page's Done: back to where the user
 * came from, the launcher or the Settings list. */
void settings_open_direct(const os_app_t *page);
void settings_page_done(void);

/* The time zone, chosen by a city near it. */
void settings_pick_zone(void);

/* App Settings: the apps with a settings page; a tap opens one. */
void settings_apps_dialog(void);

#endif
