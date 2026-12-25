/*
 * pda_radio.h — the radio for card apps (pda.h revision 69, os/pda_radio.c): the pda_radio_*
 * calls are declared in pda.h; these are for the OS.
 */
#ifndef PDA_OS_PDA_RADIO_H
#define PDA_OS_PDA_RADIO_H

#include <stdbool.h>

#include "pda.h"

void pda_radio_init(void); /* after radio_init() */
bool pda_radio_news(pda_event_t *out);
void pda_radio_remind(void);
void pda_radio_app_stopped(void);

#endif
