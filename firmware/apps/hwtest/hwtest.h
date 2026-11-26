#ifndef PDA_APP_HWTEST_H
#define PDA_APP_HWTEST_H

#include "os/os.h"

/* The Phase 1 hardware test (hidden): touch position, buttons, time, battery and the
 * brightness wheel on one screen. Opened from the console (`app hwtest`). */
extern const os_app_t hwtest_app;

#endif
