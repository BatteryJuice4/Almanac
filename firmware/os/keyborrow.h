/*
 * keyborrow — buttons an app has borrowed from the system (pda.h revision 73, 2026-12-29):
 * a PDA's front buttons, which otherwise open apps, and a phone's shortcut keys, soft keys and
 * number keys, which otherwise open apps, the menu and type. A borrowed button reaches the app
 * as its own key (pda_keys_borrow, PDA_KEY_*) and does nothing else. Given back when the app
 * closes (pda_rt_end, pda_rt_begin).
 */
#ifndef PDA_OS_KEYBORROW_H
#define PDA_OS_KEYBORROW_H

#include <stdbool.h>
#include <stdint.h>

/* Lends the buttons of `pda_bits` (PDA_KEY_BIT()s) that this device has; returns those. */
uint32_t keyborrow_set(uint32_t pda_bits);
void keyborrow_clear(void);
/* Whether the button `key` (evt_key_t) is lent to the app now (not while a dialog is open). */
bool keyborrow_has(uint16_t key);
/* Its PDA_KEY_* code, 0 for a button that is never lent. */
uint16_t keyborrow_pda_key(uint16_t key);
/* The buttons held now, as PDA_KEY_BIT()s: the arrows and the lent ones. */
uint32_t keyborrow_held(void);

#endif
