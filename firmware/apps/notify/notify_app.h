/* notify_app.h — the notification list screen (notify_app.c), opened from the
 * silkscreen's mark. */
#ifndef PDA_APPS_NOTIFY_H
#define PDA_APPS_NOTIFY_H

#include "os/os.h"

extern const os_app_t notify_app;
void notify_app_setup(void);         /* the silkscreen's mark opens it */
void notify_app_open_settings(void); /* its settings page (Settings > Notifications) */

#endif
