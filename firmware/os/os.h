/*
 * os.h — app interface, app switching, and the UI event loop (runs on core 0).
 *
 * One app runs at a time and receives every event. The loop never polls: when the queue
 * is empty it blocks in evt_get(), which lets the platform drop into its lowest power
 * state. Switching apps delivers EVT_APP_STOP to the current app, calls its stop(), then
 * starts the next one.
 */
#ifndef PDA_OS_OS_H
#define PDA_OS_OS_H

#include <stdbool.h>

#include "os/evt.h"

#define OS_APP_HIDDEN 0x01u /* not shown in the launcher (developer/test apps) */

typedef struct {
    const char *name;  /* short id, used by scripts and the console */
    const char *title; /* shown in the launcher */
    void (*start)(void);
    void (*handle)(const evt_t *e);
    void (*stop)(void);
    unsigned flags; /* OS_APP_* */
} os_app_t;

/* Initializes the event queue, framebuffer, and display. Safe without a display. */
void os_init(void);

/*
 * Runs `first`, then whatever apps it switches to, until os_quit(). A bare EVT_APP_STOP
 * (with no switch pending) returns to the home app, or quits if there is none or the
 * home app itself is stopping.
 */
void os_run(const os_app_t *first);

/* The app a bare EVT_APP_STOP returns to (the launcher). */
void os_set_home(const os_app_t *home);
const os_app_t *os_home(void);

/* Asks the current app to stop and starts `app`. Safe to call from inside handle(). */
void os_switch_app(const os_app_t *app);

/* Stops the current app and returns from os_run(). */
void os_quit(void);

const os_app_t *os_current_app(void);

#endif /* PDA_OS_OS_H */
