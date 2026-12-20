/*
 * words.h — word lists for suggestions, spelling correction and handwriting (docs/words.md).
 *
 * The lists follow the user's languages (Settings > Language): the card's
 * PDA/words/<tag>.words (read into PSRAM: hal_words_area()), and English built in. The
 * user's own words are kept in PDA/words/mine.txt. Words are compared by their keys,
 * folded as the OS compares text (ui_char_fold): "cafe" is a prefix of "Café".
 *
 * No UI here, so it is tested on the host (tests/unit/test_words.c).
 */
#ifndef PDA_OS_WORDS_H
#define PDA_OS_WORDS_H

#include <stdbool.h>
#include <stdint.h>

#define WORDS_PATH_DIR  "/sd/PDA/words"
#define WORDS_MINE      WORDS_PATH_DIR "/mine.txt"
#define WORDS_MAX       64   /* bytes of a word */
#define WORDS_MINE_MAX  2000 /* the user's own words */
#define WORDS_LISTS_MAX 4

/* Settings ▸ Words: the setting "words", these bits (default WORDS_DEFAULT). */
#define WORDS_SUGGEST 0x1
#define WORDS_CORRECT 0x2
#define WORDS_LEARN   0x4
#define WORDS_DEFAULT (WORDS_SUGGEST | WORDS_LEARN)
unsigned words_settings(void);
void words_set_settings(unsigned bits);

/* The built-in list (English), given at start by the firmware and the simulator
 * (os/words_builtin.c); other builds of this code (the desktop app) have none. */
void words_set_builtin(const uint8_t *data, uint32_t len);
void words_builtin_install(void); /* os/words_builtin.c: words_set_builtin(English) */

/* Reads the lists again (the user's languages or the card changed). The lists are also
 * read on first use and whenever the language setting changes. */
void words_reload(void);
/* Reads the lists and the text shortcuts (os/shortcuts.h) if they have not been read yet. */
void words_ready(void);

/* The lists in use, for Settings: "English (built in)", "Deutsch (de.words)", and the
 * user's languages with no list ("Русский: no list"). Returns how many lines. */
int words_describe(char lines[][48], int max);

/* Whether w (n bytes, n < 0: up to the NUL) is a word: in a list as written, with a
 * capital first letter or in capitals, with "'s" off, or one of the user's words. */
bool words_known(const char *w, int n);

/* Whether some word's key starts with p's key (handwriting: still on the way to a word). */
bool words_prefix_known(const char *p, int n);

/*
 * The likeliest longer word starting with typed (case and accents ignored), in typed's
 * case ("Caf" -> "Café"; "PAR" -> "PARIS"); the whole word goes to out. Returns its
 * length, or 0 if there is none or typed is a known word already.
 */
int words_complete(const char *typed, int n, char *out, int cap);

/*
 * A correction for w, if it is not a known word: the commonest word with the same key
 * (only case or accents differ) or one edit away (a letter left out, added, changed, or two
 * swapped), in w's case. Returns its length, or 0 to leave w as it is.
 */
int words_correct(const char *w, int n, char *out, int cap);

/*
 * Typing on number keys, one press a letter (docs/phone.md). words_key_digit: the key a folded
 * letter is on, '2'..'9' (Latin, Greek and Cyrillic), '1' for an apostrophe, 0 for the rest.
 * words_by_keys: the words the n keys can mean, the likeliest first, at most max; an apostrophe
 * may be left out. If none has just that many letters, *part is set and out[0] is the
 * beginning of the likeliest longer word. 0: no word begins so.
 * words_picked: the user took w though another came first: it comes first from now on (the
 * last WORDS_PICKS of them, in WORDS_PICKED), if the user lets it learn words.
 */
#define WORDS_PICKED WORDS_PATH_DIR "/picked.txt"
#define WORDS_PICKS  100
int words_key_digit(uint32_t cp);
int words_by_keys(const char *keys, int n, char out[][WORDS_MAX], int max, bool *part);
void words_picked(const char *w);
void words_set_common(const char *list); /* words in order, a space after each */

/* The user typed w and ended it: a word not known becomes one of theirs the second time
 * (at once with now = true: put back after a correction). Only with WORDS_LEARN on, unless
 * now. */
void words_learn(const char *w, int n, bool now);

/* The user's own words: how many, the i-th, and taking one away. */
int words_mine_count(void);
const char *words_mine_word(int i);
bool words_forget(const char *w);

#endif /* PDA_OS_WORDS_H */
