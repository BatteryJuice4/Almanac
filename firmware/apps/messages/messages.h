/* messages — text messages over the cellular module (os/cell.h, docs/cellular.md). */
#ifndef PDA_APP_MESSAGES_H
#define PDA_APP_MESSAGES_H

#include "os/os.h"

extern const os_app_t messages_app;
void messages_open_to(const char *phone); /* opens Messages to write to this number */

#endif
