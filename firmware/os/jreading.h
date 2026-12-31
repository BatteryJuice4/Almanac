/*
 * jreading.h — the reading of a Japanese word in a text (2026-12-31): Reader's hold on a word.
 * Uses the Japanese voice's dictionary on the card (SPEECH_DIR's ja-JP_dic.bin, os/jmorph.h),
 * so it needs the voice added: opened in the app's memory for one look-up, or kept open with
 * a bigger cache (jr_open) while the app runs, which reads the card less for the next. Untested
 * on hardware.
 */
#ifndef PDA_OS_JREADING_H
#define PDA_OS_JREADING_H

#include <stdbool.h>
#include <stddef.h>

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
typedef struct jr jr_t;

/* A dictionary kept open: the bytes it would take of `avail` free (up to about 1 MB, less when
 * memory is short, leaving the app 640 KB), 0 when there is too little. */
size_t jr_size(size_t avail);
/* Opens it in mem (jr_size's bytes, 8-aligned, the caller's until jr_close: allocate it where no
 * os_app_heap_release will free it): JR_OK, JR_NO_DIC, JR_NONE or JR_NO_MEMORY. */
int jr_open(jr_t **out, void *mem, size_t size);
void jr_close(jr_t *j);

/* The word holding byte `at` of text[0..n) and its reading, with j kept open (or NULL: opened
 * in the app's memory for this look-up only): JR_OK, JR_NO_DIC (the Japanese voice is not on
 * the card), JR_NONE (no Japanese word there) or JR_NO_MEMORY. */
int jr_lookup(jr_t *j, const char *text, int n, int at, jr_word_t *out);

#endif
