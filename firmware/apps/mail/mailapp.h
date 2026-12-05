#ifndef PDA_APP_MAILAPP_H
#define PDA_APP_MAILAPP_H

#include "os/os.h"

extern const os_app_t mail_app;
void mail_find_setup(void); /* registers Mail with Find (senders and subjects) */

#endif
