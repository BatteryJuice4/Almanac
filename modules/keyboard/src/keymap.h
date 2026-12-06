/*
 * keymap.h — the keyboard sled's keys (docs/keyboard.md): a thumb QWERTY in 4 rows of
 * up to 10 keys, wired as a 5 x 8 matrix. Key k (0..39, left to right, top to bottom)
 * sits at matrix row k / 8, column k % 8.
 *
 *   q  w  e  r  t  y  u  i  o  p          Fn:  1  2  3  4  5  6  7  8  9  0
 *   a  s  d  f  g  h  j  k  l  Del             @  #  $  %  &  *  -  +  =  Del
 *   Sh z  x  c  v  b  n  m  ,  Ent             Caps (  )  :  ;  "  '  /  ?  Ent
 *   Fn Home Menu Space .  <  ^  v  >           Fn Home Menu Space !  <  PgUp PgDn >
 *
 * Each key gives a USB HID usage (Keyboard/Keypad page) and whether Shift goes with it.
 * Pure data and code: the sled's firmware, the simulated sled and the tests use it.
 */
#ifndef PDA_MODULES_KBD_KEYMAP_H
#define PDA_MODULES_KBD_KEYMAP_H

#include <stdbool.h>
#include <stdint.h>

#define KEYMAP_ROWS 5 /* matrix rows (driven) */
#define KEYMAP_COLS 8 /* matrix columns (read) */
#define KEYMAP_KEYS (KEYMAP_ROWS * KEYMAP_COLS)
#define KEYMAP_USED 39 /* key 39 is a spare position */

/* Keys with a job of their own */
#define KEYMAP_SHIFT 20
#define KEYMAP_FN    30

typedef struct {
    uint8_t usage; /* 0: nothing */
    bool shift;
} keymap_key_t;

/* What key k types, with Fn held or not. */
keymap_key_t keymap_get(int k, bool fn);

/* Its name on the key cap ("q", "Del", "Fn"...), for the simulator and tests. */
const char *keymap_name(int k);
/* The key a name stands for (case-insensitive), or -1. */
int keymap_find(const char *name);
/* The key and layer that type character ch ('\n' Enter, '\b' Del), or -1. With Shift
 * held for capitals: *shift. */
int keymap_for_char(unsigned ch, bool *fn, bool *shift);

#endif
