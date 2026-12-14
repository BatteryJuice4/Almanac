/* welcome.h — the few questions of a device's first start: language, time, writing, a
 * password. Also opened later from Settings (found by searching for "welcome"). */
#ifndef PDA_APPS_WELCOME_H
#define PDA_APPS_WELCOME_H

#include "os/os.h"

extern const os_app_t welcome_app; /* "welcome" */

/* True on a device without any settings yet, or whose welcome was not finished. The boot
 * code starts welcome_app then (after the touch screen's calibration). */
bool welcome_needed(void);
/* Keeps it needed although something else (the calibration) is about to save a setting. */
void welcome_postpone(void);

#endif
