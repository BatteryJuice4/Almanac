/*
 * shortcuts.h — text shortcuts: a short code typed as a word becomes a longer text when a
 * space, a return or punctuation ends it, in any field ("omw" -> "On my way"). Backspace right
 * after puts the code back. Settings > Words > Shortcuts... edits them.
 *
 * Kept on the card in PDA/words/shortcuts.txt: a line each, the code, a tab, the text ("\n"
 * for a new line, "\\" for a backslash). Without the file there are three for the date and
 * the time. In a text, {date}, {time} and {day} become today's, written as the user writes
 * them (os/dt.h).
 */
#ifndef PDA_OS_SHORTCUTS_H
#define PDA_OS_SHORTCUTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SHORTCUTS_FILE     "/sd/PDA/words/shortcuts.txt"
#define SHORTCUTS_MAX      100
#define SHORTCUT_CODE_MAX  16  /* with its NUL */
#define SHORTCUT_TEXT_MAX  240

#define SHORTCUTS_BYTES (SHORTCUTS_MAX * (SHORTCUT_CODE_MAX + SHORTCUT_TEXT_MAX))

/* Reads them into mem (SHORTCUTS_BYTES, or NULL: none); os/words.c, with its lists. */
void shortcuts_load(void *mem);
int shortcuts_count(void);
const char *shortcuts_code(int i); /* by name */
const char *shortcuts_text(int i);
/* Why a code can't be used, for the user, or NULL. */
const char *shortcuts_check(const char *code);
/* Adds or replaces, and saves. False: no room, or the card. */
bool shortcuts_set(const char *code, const char *text);
bool shortcuts_remove(const char *code);
/* The text the code (n bytes) stands for now, its {date} and so on filled in. 0: no such code. */
int shortcuts_expand(const char *code, int n, char *out, int cap);
/* Any text with its {date}, {time} and {day} filled in (os/templates.h): those of
 * `day` (dt_days_from_civil, for an event), or today's if it is INT32_MIN. Its length. */
int shortcuts_fill(const char *text, int32_t day, char *out, int cap);

#endif
