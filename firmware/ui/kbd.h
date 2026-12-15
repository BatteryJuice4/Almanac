/*
 * kbd.h — on-screen keyboard, drawn by the OS in the silkscreen writing area.
 *
 * Tapping the "abc" or "123" corner of the writing area swaps it for the letters or the
 * numbers/symbols keyboard; Hide brings the writing area back. Keys post EVT_CHAR, so text
 * goes straight into whatever field has the focus, with the app still in view. Shift
 * applies to the next letter only. The "àé" key shows accented letters and symbols;
 * holding a key on the other pages shows its other forms ("e": è é ê ë ...).
 */
#ifndef PDA_UI_KBD_H
#define PDA_UI_KBD_H

/* With several languages (Settings > Language) the letters pages have a language key, a globe:
 * a tap shows the next language's keyboard, holding it a list of them. */

#include <stdbool.h>

#include "os/evt.h"
#include "ui/fb.h"

/* FLICK is the twelve kana keys of phones, slid on for the rest of each row.
 * KANA is the Japanese kana in their usual order, hiragana or katakana (a setting the
 * writing area shares: ui_stroke_alphabet()); there only with Japanese among the languages.
 * ALPHA shows the letters page used last: Latin, Greek or Cyrillic (the accents page
 * switches between them), or the kana while they are written. LATIN, GREEK and CYR show one of them. */
typedef enum {
    UI_KBD_OFF,
    UI_KBD_ALPHA,
    UI_KBD_NUM,
    UI_KBD_ACC,
    UI_KBD_LATIN,
    UI_KBD_GREEK,
    UI_KBD_CYR,
    UI_KBD_KANA,
    UI_KBD_FLICK
} ui_kbd_mode_t;

ui_kbd_mode_t ui_kbd_mode(void);
/* Switches mode and redraws the writing area. */
void ui_kbd_set_mode(ui_kbd_mode_t mode);

/* Draws the keyboard into the writing area (mode must not be OFF). */
void ui_kbd_draw(void);
/* Pen events inside the writing area while the keyboard is shown. */
void ui_kbd_pen(const evt_t *e);
/* Call on idle events while the pen is on the keyboard: a key held UI_HOLD_MS shows its
 * accented forms (or symbols) to slide onto; lifting the pen there types one. */
void ui_kbd_tick(void);
/* The list of keyboards (writing: of the writing area's alphabets), one for each of the user's
 * languages' ways to write: from holding the language key or the alphabet box (`key`). It takes
 * the silkscreen's pen events while it is open. */
void ui_kbd_list(bool writing, ui_rect_t key);
bool ui_kbd_list_open(void);
void ui_kbd_list_close(void);
void ui_kbd_list_draw(void);
void ui_kbd_list_pen(const evt_t *e);
/* Whether a key is being held (its choices may be showing). */
bool ui_kbd_holding(void);

#endif
