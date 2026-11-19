/*
 * os.h — app interface and the UI event loop (runs on core 0).
 *
 * This is a placeholder for the Phase 3/6 app manager: one app runs at a time and receives
 * every event. The loop never polls: when the queue is empty it blocks in evt_get(), which
 * lets the platform drop into its lowest power state.
 */
#ifndef PDA_OS_OS_H
#define PDA_OS_OS_H

#include <stdbool.h>

#include "os/evt.h"

typedef struct {
    const char *name;
    void (*start)(void);
    void (*handle)(const evt_t *e);
    void (*stop)(void);
} os_app_t;

/* Initializes the event queue, framebuffer, and display. Safe without a display. */
void os_init(void);

/* Runs `app` until it receives EVT_APP_STOP. */
void os_run(const os_app_t *app);

#endif /* PDA_OS_OS_H */
