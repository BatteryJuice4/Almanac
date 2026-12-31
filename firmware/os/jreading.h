/*
 * jreading.h — the reading of a Japanese word in a text (2026-12-31): Reader's hold on a word.
 * Uses the Japanese voice's dictionary on the card (SPEECH_DIR's ja-JP_dic.bin, os/jmorph.h),
 * opened in the app's memory only for the look-up, so it needs the voice added. Untested on
 * hardware.
 */
#ifndef PDA_OS_JREADING_H
#define PDA_OS_JREADING_H

#include <stdbool.h>

typedef struct {
    int at, len;      /* the word in the text given */
    char surface[64]; /* as written */
    char reading[96]; /* in hiragana ("" when the dictionary has none: a word it doesn't know) */
    char base[64];    /* its dictionary form (磨いた: 磨く), "" when the same */
    char base_reading[96];
} jr_word_t;

enum { JR_OK = 0, JR_NO_DIC = -1, JR_NONE = -2, JR_NO_MEMORY = -3 };

/* Is the character at text[at] Japanese (kana or kanji)? */
bool jr_is_japanese(const char *text, int n, int at);
/* Is it, or the one before it, a kanji (a word with a reading worth showing: 階段, 磨い)? */
bool jr_near_kanji(const char *text, int n, int at);
/* The word holding byte `at` of text[0..n) and its reading: JR_OK, JR_NO_DIC (the Japanese voice
 * is not on the card), JR_NONE (no Japanese word there) or JR_NO_MEMORY. */
int jr_lookup(const char *text, int n, int at, jr_word_t *out);

#endif
