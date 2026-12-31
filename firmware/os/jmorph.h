/*
 * jmorph.h — Japanese text cut into words with a MeCab dictionary, read from the card as it
 * goes (2026-12-31). Our own code: MeCab's way of finding the best words (its double-array
 * index, its unknown-word rules, the connection costs and the cheapest path), written in C for
 * Open JTalk's dictionary (naist-jdic, BSD) without MeCab itself, which is C++ and reads its
 * 107 MB dictionary into memory. It gives the same words as MeCab (tests/unit/test_jmorph.c
 * against MeCab's own output).
 *
 * The dictionary is one file on the card, made by tools/getvoices.py from Open JTalk's: a
 * header ("AJDC", version 1, four parts), then sys.dic, unk.dic, matrix.bin and char.bin as
 * MeCab writes them, each at a 4 KB boundary. Nothing of it is held in memory but a page cache
 * (JM_PAGES pages of JM_PAGE bytes).
 *
 * Work comes in steps, so the screen stays quick: jm_begin() takes a sentence, each
 * jm_step() reads the words starting at the next character, and jm_word() gives the words
 * found, "surface,features" as MeCab prints them for Open JTalk.
 */
#ifndef PDA_OS_JMORPH_H
#define PDA_OS_JMORPH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define JM_TEXT_MAX 400 /* longest sentence, in bytes (UTF-8) */
#define JM_PAGE     2048
#define JM_PAGES    96 /* 192 KB of cache (jm_open; jm_open_cache: any number) */

typedef struct jm jm_t;

enum { JM_OK = 0, JM_NO_FILE = -1, JM_BAD_FILE = -2, JM_TOO_LONG = -3, JM_FULL = -4, JM_IO = -5 };

/* The memory jm_open needs. */
size_t jm_need(void);
/* Opens the dictionary at path in mem (jm_need() bytes, 8-aligned): JM_OK or an error. */
int jm_open(jm_t **out, void *mem, const char *path);
/* The same with a cache of `pages` pages of JM_PAGE bytes (rounded down to 4, at least 4) in
 * jm_need_cache(pages) bytes: a bigger cache, kept open over many sentences, reads the card
 * less (Reader's readings, os/jreading.h). jm_pages_for: the most pages that fit in size. */
size_t jm_need_cache(uint32_t pages);
uint32_t jm_pages_for(size_t size);
int jm_open_cache(jm_t **out, void *mem, uint32_t pages, const char *path);
void jm_close(jm_t *m);

/* A sentence to cut (copied; at most JM_TEXT_MAX bytes: JM_TOO_LONG). */
int jm_begin(jm_t *m, const char *text, int len);
/* One step: 1 more to do, 0 done (the words are ready), or an error (JM_FULL: too many words
 * in the lattice; JM_IO: the card). */
int jm_step(jm_t *m);
/* The words found, in order: their count, and each "surface,features" (valid until the next
 * jm_begin). */
int jm_words(const jm_t *m);
const char *jm_word(const jm_t *m, int i);
/* Pages read from the card since opened, and found in the cache. */
void jm_stats(const jm_t *m, uint32_t *reads, uint32_t *hits);

#endif
