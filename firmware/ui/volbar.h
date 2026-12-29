/*
 * volbar.h — the volume bar (user, 2026-12-29): a narrow vertical bar at the right of the
 * app area, beside the side buttons, when a volume button is pressed: an icon for the volume
 * it changes (os/volume.h) and its level. Drag it to set the level; tap the icon to show every
 * volume side by side, each with its own bar. It goes 2 seconds after the last press or touch.
 *
 * It is drawn over whatever is there, dialogs too (an alarm ringing), keeping what is under it
 * (hal_volbar_area) and putting it back when it goes; ui_fb_flush's second overlay draws it
 * again over rows that change. A tap outside it closes it and goes nowhere else. A dialog
 * opening, or another app, takes it away. A phone's arrow keys work it (volbar_key).
 */
#ifndef PDA_UI_VOLBAR_H
#define PDA_UI_VOLBAR_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/volume.h"

#define VOLBAR_MS     2000 /* after the last press or touch */
#define VOLBAR_ALL_MS 5000 /* opened from Settings ▸ Sounds ▸ Volumes... */

void volbar_show(vol_kind_t k);      /* the one bar; again: the same, its time again */
void volbar_show_all(vol_kind_t k);  /* every volume, k marked */
void volbar_hide(void);              /* put back what was under it */
bool volbar_shown(void);
bool volbar_pen(const evt_t *e);     /* for the OS: true when the pen was the bar's */
/* The volume marked: the side buttons change it while the bar shows. */
vol_kind_t volbar_marked(void);
/* A phone's keys while it shows (user, 2026-12-29): Left and Right the volume before or after
 * (every one showing), Up and Down its level, Back closes it; any other key closes it and
 * goes on as usual (false). The side buttons are the OS's (vol_key). */
bool volbar_key(const evt_t *e);
int32_t volbar_wait_ms(void);        /* -1: not shown */
void volbar_tick(void);
void volbar_reset(void);             /* another app: gone, nothing put back */
void volbar_dialog(void);            /* a dialog opens: gone, what was under it back first */

#endif
