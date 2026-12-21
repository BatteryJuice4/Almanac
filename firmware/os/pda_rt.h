/*
 * pda_rt.h — the system side of the app API (sdk/include/pda.h): per-app state and the
 * translation of system events into pda_event_t. Used by app runtimes (lua/lua_rt.c),
 * never by apps.
 */
#ifndef PDA_OS_PDA_RT_H
#define PDA_OS_PDA_RT_H

#include <stdbool.h>
#include <stddef.h>

#include "os/evt.h"
#include "pda.h"

/* Fresh state for app `id` (its files live in /sd/PDA/appdata/<id>/): no controls,
 * menus, title or timer. `any_screen`: the app's manifest has "screen": "any", so it gets
 * the whole app area instead of PDA_SCREEN_W x PDA_SCREEN_H. */
void pda_rt_begin(const char *id, bool any_screen);
void pda_rt_end(void);
const char *pda_rt_id(void); /* the running card app's id ("" for none) */
/* The running app's package folder (its manifest), set by the runtime after
 * pda_rt_begin(); "" if unknown. */
void pda_rt_set_package_dir(const char *dir);
const char *pda_rt_package_dir(void);

/*
 * Offers a system event to the app's form first; returns true and fills `out` if there
 * is something for the app, false if the form used the event or it means nothing to an
 * app. EVT_APP_STOP is never translated.
 */
bool pda_rt_translate(const evt_t *e, pda_event_t *out);

/* The app's data folder ("/sd/PDA/appdata/<id>"). */
const char *pda_rt_data_dir(void);
/* A picture's name as apps give it (a file in the app's folder, "pkg:" in its package) as a path:
 * false if it is not a good name. */
bool pda_rt_image_path(const char *name, char *out, size_t cap);
/* Sets the app's next wake-up again (a game's frames or a tune changed: os/game.c). */
void pda_rt_arm(void);

/* pda_malloc's memory, which is part of the app heap: bytes handed out now and at most,
 * and bytes taken from the app heap for it but free again (for the simulator's host). */
void pda_rt_malloc_info(size_t *in_use, size_t *peak, size_t *spare);
/* A runtime with its own heap (Lua) answers pda_memory while it runs; NULL: pda_malloc's. */
void pda_rt_set_memory_hook(void (*hook)(pda_memory_t *out));

/* Restricts drawing to the app area for the duration of an app callback. */
/* Revision 30: a file name from a document's title (pda_save_document's rules), with
 * " n" added when n > 1 and then ext. False if it does not fit. */
bool pda_doc_file_name(const char *title, int n, const char *ext, char *out, int cap);

void pda_rt_clip_begin(void);
void pda_rt_clip_end(void);
/* For a runtime whose errors unwind past pda_rt_clip_end() (Lua's longjmp): the current
 * depth, and ending every level above `level` (the clip from before them comes back). */
int pda_rt_clip_level(void);
void pda_rt_clip_unwind(int level);

#endif /* PDA_OS_PDA_RT_H */
