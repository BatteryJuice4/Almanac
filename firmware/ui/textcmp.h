/*
 * textcmp.h — comparing text as people read it (docs/unicode.md, stage 1e).
 *
 * Searches ignore case and accents ("cafe" finds "Café", "strasse" finds "Straße"), and
 * lists sort by letter first, then accents, then case, so "é" sorts with "e" rather than
 * after "z". A letter is folded to its letter without accents (ui_char_base) in lower case
 * (utf8_lower); ß, æ, œ and ĳ become two letters, curly quotes and dashes straight ones,
 * and combining marks are skipped. Language-specific orders (Swedish å after z) come later.
 */
#ifndef PDA_UI_TEXTCMP_H
#define PDA_UI_TEXTCMP_H

#include <stdbool.h>
#include <stdint.h>

/* cp folded for comparing: 1 or 2 code points into out (0 for a combining mark). */
int ui_char_fold(uint32_t cp, uint32_t out[2]);

/* Whether needle occurs in hay (case and accents ignored). *at and *len (each may be NULL)
 * get the match's byte offset and byte length in hay. An empty needle matches at 0. */
bool ui_str_find(const char *hay, const char *needle, int *at, int *len);
/* The same for the first n bytes of hay (n < 0: up to the NUL). */
bool ui_str_find_n(const char *hay, int n, const char *needle, int *at, int *len);

/* Whether s starts with prefix (case and accents ignored); *len (may be NULL) gets the bytes
 * of s it covers. */
bool ui_str_starts(const char *s, const char *prefix, int *len);

/* Order for lists: < 0, 0 or > 0 as a sorts before, with or after b. Letters by their
 * folded form, then accents (plain first), then case (lower first); equal only if the
 * bytes are. */
int ui_str_collate(const char *a, const char *b);

#endif /* PDA_UI_TEXTCMP_H */
