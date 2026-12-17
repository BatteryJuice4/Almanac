/*
 * pda_mic.h — the system side of pda.h's microphone (revision 39; pda_mic.c).
 */
#ifndef PDA_OS_PDA_MIC_H
#define PDA_OS_PDA_MIC_H

#include <stdbool.h>

#include "os/evt.h"
#include "pda.h"

#define PDA_MIC_PERM_FILE "/flash/micperm.txt"

/* The user's answer about app `id`: 1 allowed, 0 refused, -1 never asked (-1 in set: ask
 * again). */
int pda_mic_perm(const char *id);
void pda_mic_set_perm(const char *id, int allowed);

/* From os_sys_handle(): a part's or module's event, also while a dialog, popup or menu is
 * open, so the sound goes on being taken. */
void pda_mic_handle(const evt_t *e);
/* The app is listening and this event is the microphone's sound: not the app's to see. */
bool pda_mic_owns(const evt_t *e);
/* News for the app (a PDA_EVT_MIC), if there is any. */
bool pda_mic_news(pda_event_t *out);
/* News waits, while something else is told or after a dialog: the app's loop gets an event to
 * look at. */
void pda_mic_remind(void);
void pda_mic_app_stopped(void);
bool pda_mic_on(void); /* open */

#endif /* PDA_OS_PDA_MIC_H */
