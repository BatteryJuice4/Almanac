/*
 * tune.h — tunes written as text: pda.h's notation (pda_tune_play, revision 66): notes C-B
 * with # + or -, a length after each (4 = a quarter, 8 an eighth, a dot half as long again),
 * R a rest, O1-O7 the octave, < and > one down or up, L the length after a note with none,
 * T the tempo (32-255 beats a minute), V the volume (0-15). Spaces, line ends and | are
 * left out. Games' music (os/game_tune.c) and alert sounds (os/alertsnd.c) read them.
 */
#ifndef PDA_OS_TUNE_H
#define PDA_OS_TUNE_H

#include <stdint.h>

typedef struct {
    uint16_t hz; /* 0: a rest */
    uint16_t ms;
    uint8_t vol; /* 0-15 */
} tune_note_t;

/* Reads s into out: the number of notes, or PDA_E_INVAL (not a tune) or PDA_E_LIMIT (more
 * than cap; the first cap are in out). */
int tune_parse(const char *s, tune_note_t *out, int cap);

#endif /* PDA_OS_TUNE_H */
