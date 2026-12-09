/*
 * macro.h — recording what the user does and playing it back (the Macros app, 2026-12-09;
 * plan and format in docs/decisions.md, lines in os/macro_fmt.h).
 *
 * Recording hears every event the OS loop and dialogs get (os_sys_handle) and keeps steps
 * by meaning: the app opened, the control or row tapped, the menu item chosen, the text
 * typed; a raw stroke only when nothing else fits. Before each step it notes the app and
 * screen it was on, and playback checks them, stopping with a message if they differ.
 * Playback takes one step each time the event queue has emptied (EVT_MACRO), so each step
 * sees the screen the last one left. A real tap or button stops it, except while a
 * password is being asked for: playback waits until the question is answered. Nothing is
 * recorded in the Security app, on the lock screen, or in a password field.
 */
#ifndef PDA_OS_MACRO_H
#define PDA_OS_MACRO_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/os.h"

#define MACRO_DIR        "/sd/PDA/macros"
#define MACRO_NAME_MAX   40   /* a macro's name */
#define MACRO_STEP_LIMIT 2000 /* steps one run may take */
#define MACRO_WAIT_MAX   10000

void macro_init(void);
/* os_sys_handle(), for every event first. True if the event was used (a real tap that
 * stopped playback). */
bool macro_observe(const evt_t *e);
bool macro_handle(const evt_t *e); /* EVT_MACRO */
void macro_app_started(const os_app_t *app);
void macro_tick(void);       /* timed waits, a password answered */
int32_t macro_wait_ms(void); /* until the next timed step, or -1 */

bool macro_recording(void);
bool macro_playing(void);
/* Starts recording from the launcher; `back` opens once the macro is saved (or NULL). */
bool macro_record_start(const os_app_t *back);
/* Plays a macro file; real_speed keeps its waits. False (after saying why) if it cannot. */
bool macro_play(const char *path, bool real_speed);
void macro_stop(void);

/* "/sd/PDA/macros/<name made safe>.txt"; a free one if `fresh` (" 2", " 3"... added). */
void macro_path(const char *name, bool fresh, char *out, int cap);
/* Writes a macro file: the header, the name, then `steps` (lines ending in '\n'). */
bool macro_write(const char *path, const char *name, const char *steps, int len);

#endif
