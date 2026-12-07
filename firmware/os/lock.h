/*
 * lock.h — the device lock (docs/fingerprint.md "Device lock"): with "Lock at power-on"
 * on in Security (and a password set), every time the device turns on it shows the lock
 * screen before the app it would open. The password always unlocks it; so does a known
 * finger when a fingerprint reader is plugged in (os/fprint.h). While it shows, Home, the
 * app buttons, Find and USB sync do nothing; the power button turns the device off.
 */
#ifndef PDA_OS_LOCK_H
#define PDA_OS_LOCK_H

#include <stdbool.h>

#include "os/os.h"

extern const os_app_t os_lock_app;

bool lock_enabled(void); /* "sec.lock" and a password */
void lock_set_enabled(bool on);
bool lock_active(void); /* the lock screen is up */
/* The app to run on turning on: the lock screen in front of app when the lock is on. */
const os_app_t *lock_wrap(const os_app_t *app);
/* The app to reopen after turning off from app (the locked one, not the lock screen). */
const char *lock_resume_name(const os_app_t *app);

#endif
