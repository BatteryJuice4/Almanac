/*
 * priv.h — private records (Phase 4c): a password and how private records are shown.
 *
 * Each app marks records private in its own file (CLASS:PRIVATE in .ics / .vcf,
 * "private": true in todo.json, a first line "<!-- private -->" in a memo). The mode
 * ("sec.private"): Show lists them; Mask lists them as a grey bar that opens after the
 * password; Hide leaves them out of lists and Find. Going to a less private mode asks for
 * the password. Only a salted SHA-256 of the password is stored ("sec.salt", "sec.hash").
 * This hides records on the device; the card itself is not encrypted.
 */
#ifndef PDA_OS_PRIV_H
#define PDA_OS_PRIV_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

enum { PRIV_SHOW, PRIV_MASK, PRIV_HIDE };

#define PRIV_PASSWORD_MAX 32 /* including the NUL */

int priv_mode(void);
/* Saves the mode. Asks for the password (if one is set) when it shows more than before;
 * false if it was cancelled or wrong. */
bool priv_change_mode(int mode);

bool priv_has_password(void);
bool priv_password_ok(const char *pw);
/* Sets (or with "" removes) the password and saves it. */
void priv_set_password(const char *pw);

/* Asks for the password; true if it is right or none is set. Wrong: says so. */
bool priv_unlock(void);

/* Whether a record is listed (not a private one in Hide mode) / drawn as a mask. */
bool priv_listed(bool is_private);
bool priv_masked(bool is_private);
/* Find: only in Show mode. */
bool priv_findable(bool is_private);

/* Lists: fills map with the records 0..n-1 that are listed (is_private tells which are
 * private) and returns how many; priv_map_row() finds a record's row, or -1. */
int priv_list_map(int16_t *map, int n, bool (*is_private)(int i));
int priv_map_row(const int16_t *map, int map_n, int rec);

/* Draws the mask bar for a masked record in r. */
void priv_draw_mask(ui_rect_t r);

/* For tests: the stored hash of `pw` with `salt_hex`, as 32 hex digits. */
void priv_hash(const char *salt_hex, const char *pw, char out[33]);

#endif
