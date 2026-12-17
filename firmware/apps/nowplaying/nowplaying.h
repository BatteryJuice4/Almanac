/*
 * nowplaying.h — Now Playing (docs/music.md): what the music player (os/media.h) plays, with
 * Back, Play/Pause, Next and Stop, a place slider, the volume, and the app that started it.
 * Hidden from the launcher: the note in its title row opens it.
 */
#ifndef PDA_APPS_NOWPLAYING_H
#define PDA_APPS_NOWPLAYING_H

#include "os/os.h"

extern const os_app_t nowplaying_app;

/* Opens it, coming back to the app shown now. */
void nowplaying_open(void);

#endif
