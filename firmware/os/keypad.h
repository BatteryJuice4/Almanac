/*
 * keypad.h — a phone's keys (hal_keypad() == HAL_KEYPAD_PHONE; docs/phone.md).
 *
 * The phone's raw keys (evt_key_t from KEY_SOFT1 on) come in through evt_get(), which hands them
 * to keypad_take(). What comes out is what apps and the UI toolkit know already:
 *
 *   arrows        as they are, repeating while held; with the pointer on they move it
 *   OK            EVT_CHAR '\n'; held: KEY_OK, which is holding the pen on a row. With the
 *                 pointer on: the pen, down and up, so holding and dragging work too
 *   left soft     KEY_SOFT1: Menu, or a dialog's first button; held: KEY_MENU
 *   right soft    KEY_BACK
 *   Back          rubs out a letter (repeating) while there is one to rub out, else KEY_BACK
 *   End           KEY_HOME; held: KEY_POWER
 *   0-9 * #       letters by tapping a key several times in a text field; digits anywhere else
 *                 (in a number field * is the point and # the minus). In text, # changes
 *                 abc / Abc / ABC / 123, * shows the symbols, a digit held types the digit
 *   # held        words by one press a letter (ui/wordkeys.h) or letters by tapping; for a Greek
 *                 or Cyrillic language its letters, for Japanese kana, then Latin ones (setting
 *                 keys.kind). Kana: * gives ゛ ゜ and small kana, # あ ア 123, Down makes kanji
 *   * held        the pointer on or off: for what the arrows don't reach
 *   the rest      (Call, volume, shortcuts, the lid) as they are
 *
 * Runs on the OS loop only, as hidkey_tick() does. No allocation.
 */
#ifndef PDA_OS_KEYPAD_H
#define PDA_OS_KEYPAD_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

#define KEYPAD_HOLD_MS         600  /* a key held, not pressed */
#define KEYPAD_END_HOLD_MS     1200 /* End held: off */
#define KEYPAD_TAP_MS          1000 /* the same key again within this: the next letter */
#define KEYPAD_REPEAT_DELAY_MS 450
#define KEYPAD_REPEAT_MS       110

void keypad_reset(void);
/* A raw event: true if it was used up (what it meant is in the queue). */
bool keypad_take(const evt_t *e);
/* For ui/wordkeys.c. The i-th character key 0-9 types (round); what a word begun now has:
 * 0 small letters, 1 a capital first, 2 capitals; the next of abc, Abc, ABC, 123; a key worked
 * by tapping through its characters, as without words. */
uint32_t keypad_letter(int key, int i);
int keypad_take_capitals(void);
void keypad_next_mode(void);
void keypad_tap(int key);
/* A letter is still being chosen (another tap changes it): passwords show it meanwhile. */
bool keypad_tapping(void);
void keypad_tick(uint64_t now);
int32_t keypad_next_ms(uint64_t now); /* until a tick is due, -1 = none */

/* How letters are typed now, for the status line; "" when nothing takes text. */
const char *keypad_mode_label(void);

/* The app in front takes letters without a field of its own (the launcher finds apps by them). */
void keypad_want_letters(bool on);

/* The app in front is typed into without a field (Terminal): letters, and Back always rubs out
 * ('\b'). The symbols are the app's: KEY_STAR. */
void keypad_want_typing(bool on);

/* Numbers are dialled (Calls, the call screen): digits, * and # whatever is under it, and a digit
 * held is KEY_WORDS_HELD + digit too. */
void keypad_want_dial(bool on);
bool keypad_dial(void);

bool keypad_pointer(void);
void keypad_set_pointer(bool on);

#endif
