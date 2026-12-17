/*
 * pda_media.h — the music player for card apps (pda.h revision 53, os/pda_media.c): the
 * pda_media_* calls are declared in pda.h; these are for the OS.
 */
#ifndef PDA_OS_PDA_MEDIA_H
#define PDA_OS_PDA_MEDIA_H

#include <stdbool.h>

#include "pda.h"

void pda_media_init(void); /* after media_init() */
bool pda_media_news(pda_event_t *out);
void pda_media_remind(void);
void pda_media_app_stopped(void);
/* A name of a kind (0: the app's own files) as a whole path: PDA_OK or PDA_E_INVAL. */
int pda_media_path(int kind, const char *name, char *out, int cap);

#endif
