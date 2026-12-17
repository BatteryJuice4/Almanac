/*
 * safe.h — safe mode: the device started without card apps, their background runs and
 * their reminders, so one that crashes or hangs the system can be found and deleted.
 *
 * It starts in safe mode when:
 *   - the Up button is held while it starts (from cold: a battery swap, a reset, a restart),
 *   - Settings ▸ Reset ▸ Restart in Safe Mode asked for it (/flash/safe.txt), or
 *   - the last two starts ended before the system had run a minute (a crash or hang at
 *     start: /flash/starting.txt counts them).
 * It lasts until the next restart (turning off and on keeps it). The launcher says so; a
 * card app asked to start is refused with a message; built-in apps run as usual.
 */
#ifndef PDA_OS_SAFE_H
#define PDA_OS_SAFE_H

#include <stdbool.h>

#define SAFE_SETTLED_MS 60000 /* a start that runs this long counts as a good one */

typedef enum {
    SAFE_OFF,
    SAFE_BUTTON, /* the Up button was held */
    SAFE_ASKED,  /* Settings asked for it */
    SAFE_CRASHES /* two starts in a row ended too soon */
} safe_why_t;

/* At a cold start (os_resume found no resume record): decides. */
void safe_cold_start(void);
/* After waking from off: keeps what the start before decided. */
void safe_restore(bool on);

bool safe_on(void);
safe_why_t safe_why(void);
/* The words for the start's message, or NULL when not in safe mode. */
const char *safe_message(void);

/* Called by the main loop: once the system has run SAFE_SETTLED_MS, the start was good. */
void safe_tick(void);
/* A clean stop (turning off, restarting): not a crash. */
void safe_clean_stop(void);

/* Settings: restart now in safe mode (or normally, on = false). */
void safe_restart(bool on);

#endif
