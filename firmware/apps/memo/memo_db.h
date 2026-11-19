/*
 * memo_db.h — Memo Pad storage: one Markdown file per memo in FS_DATA_DIR/memos/.
 *
 * Any *.md file in that folder is a memo (files copied in from a PC included). The memo
 * title is its first non-blank line, with a leading Markdown "#" heading mark removed.
 * Memos are listed by file name; new ones are named NNNN.md with the next free number.
 * Text is stored with LF line endings and a final newline; CRLF files are read fine.
 */
#ifndef PDA_APP_MEMO_DB_H
#define PDA_APP_MEMO_DB_H

#include <stdbool.h>

#define MEMO_DIR       "/flash/data/memos"
#define MEMO_MAX       128 /* memos listed (later: PSRAM) */
#define MEMO_TEXT_MAX  4096 /* editable size, including the NUL */
#define MEMO_TITLE_MAX 32
#define MEMO_NAME_MAX  40

/* Takes the memo list's memory from the app heap; call once in the app's start(). */
bool memo_db_init(void);

/* Scans the folder. Returns the number of memos (also memo_db_count()). */
int memo_db_load(void);
int memo_db_count(void);
const char *memo_db_title(int i);
const char *memo_db_name(int i);

/*
 * Reads memo i into buf. Returns the length, or a negative HAL_FS_E* code; a memo
 * bigger than cap - 1 returns HAL_FS_ENOSPC (buf holds the start: show it read-only).
 */
int memo_db_read(int i, char *buf, int cap);

/*
 * Saves text as memo i, or as a new memo if i < 0. Returns the memo's index after the
 * list is re-sorted, or a negative HAL_FS_E* code. An empty (all blank) text deletes the
 * memo instead and returns -1 with no error logged.
 */
int memo_db_save(int i, const char *text);

int memo_db_delete(int i);

/* Title of a memo text (first non-blank line, heading mark removed). */
void memo_title_of(const char *text, char *out, int cap);

#endif
