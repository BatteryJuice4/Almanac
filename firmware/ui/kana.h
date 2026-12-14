/*
 * kana.h — Japanese typed as romaji: "ka" becomes か as it is written, from the on-screen
 * keyboard, the writing area and real keyboards alike (docs/unicode.md "Japanese").
 */
#ifndef PDA_UI_KANA_H
#define PDA_UI_KANA_H

#include <stdbool.h>
#include <stdint.h>

#define KANA_PEND 4  /* letters waiting for the rest of their syllable, at most */
#define KANA_OUT  32 /* room ui_kana_type needs */

/* The letters waiting before the cursor (`pend`, np of them), the character before those
 * (0: none) and the one typed now: what takes the place of pend, as UTF-8 with its NUL in out.
 * Returns its length; *rest is how many of its last bytes are letters still waiting. A
 * character that is not a letter ends the syllable first ("n " -> "ん "), and , . - [ ] and
 * others become Japanese signs (not after a digit). */
int ui_kana_type(const char *pend, int np, uint32_t before, uint32_t ch, bool katakana,
                 char out[KANA_OUT], int *rest);

#endif
