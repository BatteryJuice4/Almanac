/*
 * pda_play.h — the system side of pda.h's sound playing (revision 49; pda_play.c).
 */
#ifndef PDA_OS_PDA_PLAY_H
#define PDA_OS_PDA_PLAY_H

#include <stdbool.h>

#include "os/evt.h"
#include "pda.h"

/* Plays the WAV at a full path (pda_play has checked the app may read it). */
int pda_play_path(const char *path, int volume);
bool pda_play_on(void); /* a sound plays, or waits for the speaker */
/* From os_sys_handle(): a part's or module's event, also while a dialog is open. */
void pda_play_handle(const evt_t *e);
/* The event is the playing's link traffic, not news for the app. */
bool pda_play_owns(const evt_t *e);
/* News for the app (a PDA_EVT_PLAYED), if there is any. */
bool pda_play_news(pda_event_t *out);
/* Posts a nudge if news waits (after a dialog took the events). */
void pda_play_remind(void);
void pda_play_app_stopped(void);

#endif
