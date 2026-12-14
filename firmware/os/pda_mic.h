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

/* A part's or module's event while the app may be listening. 1: *out is a PDA_EVT_MIC;
 * -1: it was the microphone's and nothing is new; 0: not the microphone's. */
int pda_mic_event(const evt_t *e, pda_event_t *out);
/* A dialog is closed: what came meanwhile is taken. */
void pda_mic_after_dialog(void);
void pda_mic_app_stopped(void);

#endif /* PDA_OS_PDA_MIC_H */
