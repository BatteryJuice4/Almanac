/*
 * toast.h — a short message with an optional action, such as "Memo deleted   Undo" (2026-12-17).
 *
 * A dark bar just above the bottom of the app area for a few seconds, over whatever the app
 * draws (it is drawn again whenever its rows change: ui_fb_flush's overlay). Tapping its action
 * posts EVT_TOAST with ctl.value 1; when it goes without that, EVT_TOAST with ctl.value 0, so an
 * app can finish what it kept for an undo. Either way EVT_REDRAW follows, to paint under it.
 * A tap on the bar beside the action closes it; taps elsewhere go to the app as before. A new
 * one replaces the old (which gets its EVT_TOAST 0); changing apps takes it away silently.
 * pda.h revision 54 is pda_toast().
 */
#ifndef PDA_UI_TOAST_H
#define PDA_UI_TOAST_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

#define UI_TOAST_MS        4000  /* with an action */
#define UI_TOAST_MS_PLAIN  2500  /* without */
#define UI_TOAST_MS_MAX    10000

/* Shows it; action NULL or "" for none, ms 0 for the usual time. Returns its id (> 0),
 * the ctl.id of its EVT_TOAST. Texts are translated like any label (os/tr.h). */
uint16_t ui_toast(const char *text, const char *action, int ms);
/* Takes it away now (no EVT_TOAST; EVT_REDRAW if one was showing). */
void ui_toast_hide(void);
bool ui_toast_shown(void);
/* With keys (a phone): its action, or NULL; the left soft key works it. */
const char *ui_toast_action(void);
bool ui_toast_key(const evt_t *e);
/* For the OS: a pen event on the bar (true: it was the toast's), the time it has left
 * (-1: none) and its end; ui_toast_reset when apps change. */
bool ui_toast_pen(const evt_t *e);
int32_t ui_toast_wait_ms(void);
void ui_toast_tick(void);
void ui_toast_reset(void);
/* A dialog opens (ui_fb_save_rows): it goes quietly, and ui_toast_post_owed (the app loop's
 * ui_modal_post_missed) later tells the app and has it paint under where it was. */
void ui_toast_dialog(void);
void ui_toast_post_owed(void);

#endif
