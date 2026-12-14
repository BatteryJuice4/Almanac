/*
 * part.h — what this device can do, and where each thing comes from (docs/porting.md).
 *
 * A feature (PDA_FEAT_* in pda.h: the location, a camera, NFC...) is here in one of three
 * ways: not at all, from a part built into the device (hal_features(), hal_part()), or from
 * the expansion module that is in. When both are there the module is used, unless the user
 * chose the built-in part (Settings > Parts, setting "part.<name>" = "builtin").
 *
 * The services (os/gps.c, os/camera.c, ...) talk to their part through this file and never
 * ask which module is in, so a GPS soldered into a device works with the same code. For a
 * module the calls go to os/exp.c and hal_exp_*; for a built-in part to hal_part_*.
 *
 * News comes as events with the ids of os/exp.h (EXP_EV_READY, EXP_EV_REMOVED,
 * HAL_EXP_EV_UART, HAL_EXP_EV_INT): EVT_EXP from the module, EVT_PART from a built-in part
 * (ctl.value = its index). part_event() says whether an event is about a feature. When the
 * source changes while it is in use (a module plugged in over a built-in part, or taken out
 * again) the service hears EXP_EV_READY once more: its part starts afresh.
 * EVT_FEATURE tells everyone that a feature came, went or moved: ctl.id = PDA_FEAT_*,
 * ctl.value = PDA_HERE_*.
 */
#ifndef PDA_OS_PART_H
#define PDA_OS_PART_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "os/evt.h"
#include "os/exp.h"

/* At start, before the services; then part_start() after them powers what they keep on. */
void part_init(void);
void part_start(void);

/* PDA_HERE_NO, PDA_HERE_BUILTIN or PDA_HERE_MODULE: what is used for the feature now. */
int part_src(int feat);
/* Both are there: the user has a choice. */
bool part_has_both(int feat);
/* The user's choice (kept): the built-in part even while a module is in. */
bool part_prefers_builtin(int feat);
void part_set_builtin(int feat, bool builtin);

/* The feature's names: "location" (manifests, Lua, settings) and "GPS" (shown to people).
 * NULL for a number that is no feature. part_by_name: PDA_FEAT_*, or 0. */
const char *part_name(int feat);
const char *part_title(int feat);
int part_by_name(const char *name);
/* What to plug in for it ("a GPS module"), or NULL if no module brings it. */
const char *part_module_hint(int feat);
/* The name of what provides it: the module's name, or the built-in part's. "" if none. */
const char *part_provider(int feat);

/* ---- For the services ---- */

/* Its part is powered, so it can be talked to. */
bool part_powered(int feat);
/* Keeps a part that is only powered for its app (EXP_FLAG_APP_POWER) on, as exp_keep_on();
 * it stays so when the source changes. The second one is for before exp_init(). */
void part_keep_on(int feat, bool on);
void part_keep_on_from_boot(int feat, bool on);
/* Airplane mode turned on or off (os/air.h). */
void part_air_changed(void);
/* Its UART. Opening is only needed for another speed than the part's own (0: its own). */
bool part_uart_open(int feat, uint32_t baud);
int part_uart_write(int feat, const uint8_t *data, int len);
int part_uart_read(int feat, uint8_t *buf, int cap);
int part_i2c(int feat, uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx);
/* The EXP_EV_* or HAL_EXP_EV_* id if the event is about this feature's part, else 0. */
int part_event(const evt_t *e, int feat);
/* An event of any part or module, for apps that draw what is there again. */
static inline bool part_news(const evt_t *e)
{
    return e->type == EVT_EXP || e->type == EVT_PART;
}

/* ---- From the OS ---- */

void part_app_starting(const char *app);
void part_app_stopped(const char *app);
/* From os/exp.c: the module was identified (returns true if a service wants it kept on),
 * or went. */
bool part_module_in(const exp_module_t *m);
void part_module_out(void);
/* The features a module brings (a set of HAL_FEAT bits). */
uint32_t part_module_features(const exp_module_t *m);

#endif /* PDA_OS_PART_H */
