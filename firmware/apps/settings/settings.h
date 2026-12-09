#ifndef PDA_APP_SETTINGS_H
#define PDA_APP_SETTINGS_H

#include "os/os.h"

extern const os_app_t settings_app;

/* Settings > Apps: the apps with a settings page; a tap opens one (also Options). */
void settings_apps_dialog(void);

#endif
