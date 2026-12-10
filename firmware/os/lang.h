/*
 * lang.h — the user's languages and apps' text (docs/unicode.md).
 *
 * The user keeps up to LANG_MAX languages in order (Settings > Language), as BCP 47 tags
 * ("de-CH", "es-419"), in the setting "lang" ("de-CH,de,en"; "en" when unset). An app
 * lists its languages in its manifest, its default first; lang_pick() chooses the one to
 * show. Its text comes from string files in its package, lang/<tag>.txt:
 *
 *     # comment
 *     key = text with \n, \t, \\ and \{ escapes, {1}..{9} for arguments
 *     verses.one = {1} verse
 *     verses.other = {1} verses
 *
 * No calls to the HAL or the UI here but the setting, so the matching and the files are
 * tested on the host (tests/unit/test_lang.c).
 */
#ifndef PDA_OS_LANG_H
#define PDA_OS_LANG_H

#include <stdbool.h>

#define LANG_MAX     4  /* languages in the user's list */
#define LANG_TAG_MAX 12 /* characters in a tag */

typedef struct {
    const char *tag;
    const char *name;    /* in its own language: "Deutsch (Schweiz)" */
    const char *english; /* "German (Switzerland)" */
} lang_info_t;

/* The languages Settings offers: those the fonts can write (Latin, Greek, Cyrillic). */
extern const lang_info_t lang_known[];
extern const int lang_known_count;
/* A known language by tag (any letter case), or NULL. */
const lang_info_t *lang_info(const char *tag);

/* The alphabet a language is written in: a script subtag decides ("sr-Latn"), else the
 * language ("el" Greek; "be", "bg", "mk", "ru", "sr", "uk" Cyrillic; the rest Latin). */
typedef enum { LANG_SCRIPT_LATIN, LANG_SCRIPT_GREEK, LANG_SCRIPT_CYRILLIC } lang_script_t;
lang_script_t lang_script(const char *tag);

/* Whether tag is a well-formed BCP 47 tag of the kinds used here: a 2-3 letter language,
 * then optionally a 4-letter script, a 2-letter or 3-digit region, and variants of 5-8
 * letters or digits (or 4 starting with a digit), joined by '-' (or '_'). At most LANG_TAG_MAX
 * characters. */
bool lang_tag_ok(const char *tag);
/* Writes tag in its usual case ("DE_ch" -> "de-CH", "sr-latn" -> "sr-Latn"). */
void lang_tag_norm(const char *tag, char out[LANG_TAG_MAX + 1]);

/* The user's list: fills tags, returns how many (1..LANG_MAX; "en" when unset). */
int lang_user(char tags[LANG_MAX][LANG_TAG_MAX + 1]);
/* Saves the list (bad or repeated tags are left out; an empty list means "en"). */
void lang_user_set(const char *const *tags, int n);

/*
 * The best of have[0..nh) for the wanted tags in order: for each wanted tag, the tag
 * itself and then its shorter forms ("de-CH", "de"), each matched exactly or as the start
 * of one of have's tags (a user's "pt" takes an app's "pt-BR"). Returns the index in
 * have, or 0 (the app's default) when nothing matches. Letter case does not matter.
 */
int lang_pick(const char *const *want, int nw, const char *const *have, int nh);
/* The same against the user's list. */
int lang_pick_user(const char *const *have, int nh);

/* CLDR's plural category of the whole number n in language tag: "zero", "one", "two",
 * "few", "many" or "other". */
const char *lang_plural(const char *tag, long n);

/* The text of key in a string file (text, len bytes): a pointer to it, raw (escapes and
 * {n} not yet replaced), and its length in *n. NULL if the key is not there. */
const char *lang_find(const char *text, int len, const char *key, int *n);
/* raw text (n bytes, as lang_find gives it) with its escapes and {1}..{9} replaced by args
 * (NULL-ended; a missing one is left as "{n}") into out; returns the length written
 * (always NUL-ended, never cut inside a character). */
int lang_format(const char *raw, int n, const char *const *args, char *out, int cap);

#endif /* PDA_OS_LANG_H */
