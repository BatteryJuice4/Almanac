/*
 * screenrd.h — the screen reader (Settings ▸ Comfort ▸ Screen Reader, 2026-12-30): says what
 * is selected or tapped (ui/say.h) in the reading voice of Settings ▸ Voices. Its voice is
 * opened beside the app (speech_open_aside: memory nobody uses while it speaks, else the far
 * end of the app heap) when it first has something to say, and closed after a while quiet, or
 * when the app changes if it took some of the app heap (the 8 MB board: 0.6 MB with US English); while an app has a voice open it speaks in that one when it is
 * quiet, and is silent while the app reads aloud.
 */
#ifndef PDA_OS_SCREENRD_H
#define PDA_OS_SCREENRD_H

#include <stdbool.h>
#include <stdint.h>

/* Reads the setting "access.reader" (at boot and when it changes). */
void screenrd_init(void);
void screenrd_set(bool on);
bool screenrd_on(void);
/* Says `text` in the screen reader's voice, on or off (os/announce.h): false if it can't (the
 * screen is off, no voice). It replaces what waits, as ui_say. */
bool screenrd_announce(const char *text);
bool screenrd_saying(void); /* something waits to be said, or is being said */
/* Touch to hear ("access.reader_touch"): a first tap only says what is there (ui/say.h). */
void screenrd_set_touch(bool on);
bool screenrd_touch(void);

/* The event loops, before they wait: says what waits to be said, and how soon it next has
 * work (-1: none). */
void screenrd_check(void);
int32_t screenrd_wait_ms(void);
/* The app in front is stopping: its voice goes. */
void screenrd_app_stop(void);
/* What it last began to say ("" if nothing): for tests (the simulator's `said`). */
const char *screenrd_last(void);

#endif
