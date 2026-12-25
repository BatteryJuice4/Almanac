/*
 * radio_app.h — Radio (docs/radio.md): FM, AM, shortwave and longwave from the receiver built
 * in or on the Radio module (os/radio.h). The band, the frequency with its station's name and
 * radio text, seek and step, the presets (PDA/radio/presets.json), the volume, a sleep timer.
 * The radio goes on when the app closes; the antenna in the title row of the app list opens it
 * again, and its hold menu stops it.
 */
#ifndef PDA_APPS_RADIO_H
#define PDA_APPS_RADIO_H

#include "os/os.h"

extern const os_app_t radio_app;

/* The launcher's title-row icon (16 x 16, launcher_sysicons.c). */
extern const uint8_t radio_title_icon[32];

#endif
