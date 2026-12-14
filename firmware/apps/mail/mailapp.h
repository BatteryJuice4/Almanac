#ifndef PDA_APP_MAILAPP_H
#define PDA_APP_MAILAPP_H

#include "os/os.h"

extern const os_app_t mail_app;
void mail_open_to(const char *address); /* opens Mail on a new message to this address */
void mail_find_setup(void); /* registers Mail with Find (senders and subjects) */

#endif
