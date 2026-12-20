/*
 * calls.h — Calls, a phone's calls (os/call.h, docs/phone.md): the list of them and dialling
 * (calls.c), and the screen of the call itself (call_screen.c), which opens over any app.
 */
#ifndef PDA_APP_CALLS_H
#define PDA_APP_CALLS_H

#include "os/os.h"

extern const os_app_t calls_app;
void calls_setup(void); /* at start: the call screen, names from Address Book */
bool call_screen_run(void);
/* Dials, and says why not in a dialog (false). */
bool calls_dial(const char *number);

#endif
