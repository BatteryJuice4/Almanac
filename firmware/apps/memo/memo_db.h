/*
 * memo_db.h — Memo Pad storage: one Markdown file per memo in FS_DATA_DIR/memos/.
 *
 * Any *.md file in that folder is a memo (files copied in from a PC included). The memo
 * title is its first non-blank line, with a leading Markdown "#" heading mark removed.
 * Memos are listed by file name; new ones are named NNNN.md with the next free number.
 * Text is stored with LF line endings and a final newline; CRLF files are read fine.
 * A private memo (os/priv.h) starts with the line MEMO_PRIVATE_MARK, which memo_db_read()
 * leaves out and memo_db_save() writes back.
 */
#ifndef PDA_APP_MEMO_DB_H
#define PDA_APP_MEMO_DB_H

#include <stdbool.h>

#define MEMO_DIR       "/sd/PDA/memos"
#define MEMO_MAX       2000  /* memos listed (list on the app heap, ~210 KB) */
#define MEMO_TEXT_MAX  16384 /* editable size, including the NUL (app heap) */
#define MEMO_TITLE_MAX 64 /* 21 Japanese characters */
#define MEMO_NAME_MAX  40
#define MEMO_PRIVATE_MARK "<!-- private -->"
/* memo_db_read: a private memo sealed (os/seal.h) with a key not unlocked. With encryption
 * on, a private memo is the mark line and one line SEAL_MARK... holding the text. */
#define MEMO_E_SHUT (-50)

/* Takes the memo list's memory from the app heap; call once in the app's start(). */
bool memo_db_init(void);

/* Scans the folder. Returns the number of memos (also memo_db_count()).
 * Titles and private marks are read from the files when first asked for. */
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
/* The same, and marks the memo private or not. */
int memo_db_save_ex(int i, const char *text, bool priv);
bool memo_db_private(int i);
/* Private, sealed, the key not unlocked: its title is "" and it can't be read. */
bool memo_db_shut(int i);
/* Encryption turned on or off: every private memo written again, sealed or open. Returns
 * how many, or -1 if one is shut (those before it are done). */
int memo_db_reseal(void);

int memo_db_delete(int i);

/* Saves text as a new memo without memo_db_init() (a quick note over another app): the next
 * free number from the folder. Memo Pad's list, if loaded, gets it too. 0 or HAL_FS_E*. */
int memo_db_add(const char *text);

/* Title of a memo text (first non-blank line, heading mark removed). */
void memo_title_of(const char *text, char *out, int cap);

#endif
