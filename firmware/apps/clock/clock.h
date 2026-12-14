#ifndef PDA_APP_CLOCK_H
#define PDA_APP_CLOCK_H

#include "os/os.h"

extern const os_app_t clock_app;

/* Re-arms the saved daily alarm (called at boot from apps_setup()). */
void clock_init(void);
/* Opens the Clock at Set Clock (Settings > Date and Time); OK and Cancel go back there. */
void clock_open_set(void);

#endif
