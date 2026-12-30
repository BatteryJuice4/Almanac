/* set_pages.h — Settings' own pages (set_pages.c, set_power.c): apps hidden from the launcher,
 * each opened from the list and going back to it with Done. */
#ifndef PDA_APPS_SET_PAGES_H
#define PDA_APPS_SET_PAGES_H

#include "os/os.h"

extern const os_app_t display_app;  /* "setdisplay" */
extern const os_app_t comfort_app;  /* "setcomfort": bold text, larger buttons, left-handed */
extern const os_app_t speak_app;    /* "setspeak": the time, messages and alarms said aloud */
extern const os_app_t voices_app;   /* "setvoices": the voices that read aloud (set_voices.c) */
extern const os_app_t closed_app;   /* "setclosed": a phone's lid: sleep or doze, the small screen,
                                       the flashlight's brightness (docs/phone.md) */
extern const os_app_t datetime_app; /* "setdates" */
extern const os_app_t power_app;    /* "setpower" */
extern const os_app_t battuse_app;  /* "battuse": Power ▸ Battery Use... */
extern const os_app_t buttons_app;  /* "setbuttons" */
extern const os_app_t about_app;    /* "about" */
extern const os_app_t reset_app;    /* "reset" */

/* The app the user wants on one of the four app buttons ("key.app1".."key.app4", an app's
 * name), or NULL for the one it came with (os_set_key_choice). */
const os_app_t *set_key_choice(evt_key_t key);
bool set_keys_changed(void);

#endif
