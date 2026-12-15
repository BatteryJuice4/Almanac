/*
 * silk.h — the silkscreen area below the app area (y 240 to the bottom), drawn by the OS.
 *
 * It lays itself out for the room the panel leaves (ui_silk_height()):
 *   - tall (140 rows or more, the 2.7" panel): soft buttons Home, Menu, Calc, Find in a
 *     row on top, the writing area below;
 *   - compact (the 4.4" panel's 80 rows): Home and Menu in a column on the left, Calc and
 *     Find on the right, the writing area between them.
 * The buttons post KEY_HOME etc. The writing area is split into letters (left) and
 * numbers (right). Strokes written there
 * are read by the recognizer (ui/stroke.h) and typed into the focused field; a stroke
 * from the writing area up into the app area opens the stroke help chart. The "abc" /
 * "123" corners open the on-screen keyboard (ui/kbd.h) in the writing area.
 */
#ifndef PDA_UI_SILK_H
#define PDA_UI_SILK_H

#include "os/evt.h"
#include "ui/fb.h"
#include "ui/stroke.h"

/* Geometry of the current layout. */
bool ui_silk_compact(void);
ui_rect_t ui_silk_write_rect(void); /* the writing area */
int ui_silk_divider_x(void);        /* letters left of this, numbers right */
ui_rect_t ui_silk_kbd_rect(void);   /* where the on-screen keyboard goes */

void ui_silk_draw(void);
/* The notification mark at the top right of the writing area: count notifications,
 * fresh = some not yet looked at (drawn reversed); 0 hides it. True if it changed (the
 * caller redraws the silkscreen if it owns it). */
bool ui_silk_set_notes(int count, bool fresh);
void ui_silk_set_notes_open(void (*open)(void)); /* a tap on the mark */
/* Do Not Disturb's mark, a bell crossed out left of that one: a tap turns it off
 * (os/sounds.h). True if it changed, as above. */
bool ui_silk_set_dnd(bool on);
/* A macro is being recorded (os/macro.c): a "Stop" mark on the writing area calls `stop`
 * when tapped. NULL: no mark. Redraw the silkscreen after. */
void ui_silk_set_rec(void (*stop)(void));
ui_rect_t ui_silk_rec_rect(void);

/* Pen events that started on the silkscreen. */
void ui_silk_pen(const evt_t *e);
/* On idle events while the pen is on the silkscreen: holding the alphabet box. */
void ui_silk_tick(void);

/* Back to the writing area and no pen tracking (the OS calls this when an app starts). */
void ui_silk_reset(void);
/* Whether the pen is holding the Home button, and letting go of it without a press (the OS
 * takes a picture of the screen with it: os/screenpic.h). */
bool ui_silk_home_held(void);
void ui_silk_let_go(void);
/* Input that didn't come from the writing area (a tap elsewhere, a key): an accent stroke
 * no longer changes the letter written last. */
void ui_silk_forget(void);
/* Called for each EVT_CHAR: one of the writing area's own, or typed elsewhere. */
void ui_silk_saw_char(void);

/* Japanese: whether kana are offered (it is one of the user's languages), the alphabet in use
 * ("かな", "カナ", "abc") and the next one (kana_only: of those three). */
bool ui_silk_kana(void);
const char *ui_silk_alphabet_label(void);
int ui_silk_alphabets(const ui_alphabet_t **list); /* those offered, the first language's first */
void ui_silk_next_alphabet(bool kana_only);
void ui_silk_set_alphabet(ui_alphabet_t a);

#endif /* PDA_UI_SILK_H */
