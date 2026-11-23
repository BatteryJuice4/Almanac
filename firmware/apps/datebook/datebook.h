#ifndef PDA_APP_DATEBOOK_H
#define PDA_APP_DATEBOOK_H

#include "os/os.h"

extern const os_app_t datebook_app;

/* Arms the next Date Book reminder from the file (boot, and after the clock is set). */
void datebook_init(void);
void datebook_find_setup(void); /* registers Date Book with Find */
void datebook_beam_setup(void); /* registers Date Book to receive beamed events */

#endif
