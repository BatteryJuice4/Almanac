/*
 * utf8.h — reading and writing UTF-8 text (docs/unicode.md).
 *
 * All text in the OS is UTF-8 and lengths are in bytes. These helpers keep code from
 * cutting a character in two. A byte that does not start a valid sequence (a stray
 * continuation byte, an overlong or cut-off sequence, a surrogate, past U+10FFFF) reads as
 * one character, U+FFFD, one byte long, so bad text never stalls a loop.
 */
#ifndef PDA_UI_UTF8_H
#define PDA_UI_UTF8_H

#include <stdbool.h>
#include <stdint.h>

#define UTF8_BAD 0xFFFDu

/* The character at s, reading at most n bytes (n < 0: up to the NUL). *len (may be NULL)
 * gets its length in bytes. At the end (n == 0 or a NUL) returns 0 with *len 0. */
uint32_t utf8_decode(const char *s, int n, int *len);

/* Writes cp (a bad one as U+FFFD) into out; returns its length, 1-4. */
int utf8_encode(uint32_t cp, char out[4]);

/* The index after the character starting at i, in text of n bytes (n < 0: NUL-ended). */
int utf8_next(const char *s, int i, int n);

/* The index of the character before index i (0 stays 0). */
int utf8_prev(const char *s, int i);

/* The largest character boundary at or before n: how much of s's first n bytes can be
 * kept without cutting a character. */
int utf8_clip(const char *s, int n);

/* Characters in the first n bytes (n < 0: NUL-ended). */
int utf8_count(const char *s, int n);

/* Letter case for Latin, Greek and Cyrillic letters (others are returned unchanged); İ and
 * ı follow the general rules, not Turkish ones, and ß has no single capital. */
uint32_t utf8_lower(uint32_t cp);
uint32_t utf8_upper(uint32_t cp);
/* Whether cp is a Latin, Greek or Cyrillic letter (ASCII letters too). */
bool utf8_is_letter(uint32_t cp);

/* Whether byte c continues a character (10xxxxxx). */
static inline bool utf8_is_cont(char c)
{
    return ((unsigned char)c & 0xC0) == 0x80;
}

#endif /* PDA_UI_UTF8_H */
