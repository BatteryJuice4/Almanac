/*
 * kanji.h — kana to kanji (docs/kanji.md): the dictionary PDA/words/ja.kanji on the card, read
 * 4 KB at a time, and the choices the user made before (PDA/words/kanji.txt). Without the file
 * kanji_ready() is false and typing stays kana: nothing of it is in the firmware but this code.
 */
#ifndef PDA_OS_KANJI_H
#define PDA_OS_KANJI_H

#include <stdbool.h>
#include <stdint.h>

#define KANJI_READ  40  /* kana converted at once, at most */
#define KANJI_BYTES (KANJI_READ * 3)
#define KANJI_TEXT  128 /* bytes of a phrase as written, with its NUL */
#define KANJI_SEGS  24  /* phrases */
#define KANJI_OPTIONS 14 /* ways to write one, shown */

typedef struct {
    uint8_t start, len; /* its kana: bytes of the reading */
    char text[KANJI_TEXT];
} kanji_seg_t;

bool kanji_ready(void); /* the card has the dictionary */

/* Room for the phrases being chosen in a field (ui/form.c), kept with the dictionary in
 * PSRAM; NULL if there is none. */
typedef struct {
    char kana[KANJI_BYTES + 1]; /* what was typed */
    kanji_seg_t seg[KANJI_SEGS];
    char option[KANJI_OPTIONS][KANJI_TEXT]; /* of the phrase looked at */
    bool changed[KANJI_SEGS];               /* the user chose it */
} kanji_work_t;
kanji_work_t *kanji_work(void);

/* The likeliest way to write the kana (UTF-8, n bytes), phrase by phrase; how many phrases,
 * 0 if it can't (no dictionary, too long, not kana). */
int kanji_convert(const char *kana, int n, kanji_seg_t *segs, int max);

/* Ways to write one phrase, likeliest first, its hiragana and katakana among them. */
int kanji_options(const char *kana, int n, char out[][KANJI_TEXT], int max);

/* A suggestion while typing: the likeliest word whose reading begins with the kana (n bytes, two
 * kana at least), as long or up to four kana longer, not written as typed. Its text into out and its reading (hiragana) into reading; the
 * text's bytes, 0 if there is none; *word: the kana are a word themselves. Reads a few blocks of the card at most. */
int kanji_predict(const char *kana, int n, char *out, int cap, char *reading, int rcap, bool *word);

/* The user chose `text` for these kana: its word comes first from now on. */
void kanji_learn(const char *kana, int n, const char *text);

#endif
