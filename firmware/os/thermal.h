/*
 * thermal.h — a session with the thermal camera module (docs/thermal.md): HELLO (again
 * until INFO comes), START / STOP, frames of temperatures put together from their parts.
 * The Thermal app opens it with memory from its heap and passes EVT_EXP events (the
 * module's UART) to thermal_handle() and its timer ticks to thermal_tick(); news comes
 * back through the listener.
 */
#ifndef PDA_OS_THERMAL_H
#define PDA_OS_THERMAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/therm_proto.h"

typedef enum {
    THERMAL_EV_INFO = 1, /* the module answered HELLO: thermal_info() */
    THERMAL_EV_FRAME,    /* a whole frame arrived: thermal_frame() */
    THERMAL_EV_ERROR,    /* the module reported a problem: thermal_error() */
} thermal_ev_t;

typedef void (*thermal_listener_t)(thermal_ev_t ev);

size_t thermal_mem_size(void);
/* Starts a session (sends HELLO). mem: thermal_mem_size() bytes, kept until close. */
void thermal_open(void *mem, size_t cap, thermal_listener_t fn, uint32_t now);
void thermal_close(void); /* sends STOP */
bool thermal_ready(void); /* INFO has arrived */
const therm_info_t *thermal_info(void);

/* Frames at a THERM_RATE_* and an emissivity (10..100 %), until thermal_stop(). */
bool thermal_start(int rate, int emissivity_pct);
void thermal_stop(void);
/* The newest whole frame: THERM_PIXELS temperatures in 0.01 °C, row-major; NULL before
 * the first. *ambient: the sensor's own temperature; *number: the module's frame count. */
const int16_t *thermal_frame(int16_t *ambient, uint16_t *number);
int thermal_error(void);        /* the last THERM_ERR_*, 0 for none */
unsigned thermal_dropped(void); /* frames lost to damaged or missing parts */

void thermal_handle(const evt_t *e); /* EVT_EXP from the app (the UART's bytes) */
void thermal_tick(uint32_t now);     /* HELLO again while the module has not answered */

#endif
