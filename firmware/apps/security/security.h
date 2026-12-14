/* security.h — the Security app: password and private records (os/priv.h). */
#ifndef PDA_APPS_SECURITY_H
#define PDA_APPS_SECURITY_H

#include "os/os.h"

extern const os_app_t security_app;

/* Asks for a new password twice. True if one was set. */
bool security_new_password(void);

#endif
