/*
 * weather_app.h — Weather (docs/weather.md).
 */
#ifndef PDA_APPS_WEATHER_APP_H
#define PDA_APPS_WEATHER_APP_H

#include <stdbool.h>

#include "os/os.h"

extern const os_app_t weather_app;

/* The Preferences dialog (service, key, units, city, GPS); Settings opens it too. True
 * if OK saved them. */
bool weather_prefs_dialog(void);

#endif
