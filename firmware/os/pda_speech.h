/*
 * pda_speech.h — text read aloud for card apps (pda.h revision 75, os/pda_speech.c): the
 * pda_speech_* calls are declared in pda.h; these are for the OS.
 */
#ifndef PDA_OS_PDA_SPEECH_H
#define PDA_OS_PDA_SPEECH_H

#include <stdbool.h>

#include "os/evt.h"
#include "pda.h"

/* EVT_SPEECH as PDA_EVT_SPEECH, if the running card app opened the voice. */
bool pda_speech_translate(const evt_t *e, pda_event_t *out);
void pda_speech_app_stopped(void); /* before the app's memory goes */

#endif
