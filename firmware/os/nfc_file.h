/*
 * nfc_file.h — saved tags on the card, in FS_DATA_DIR/nfc/ (format approved 2026-11-24):
 *
 *   <stem>.bin   the tag's memory image (nfc_tag.h: every page of a Type 2 tag, a Type 4
 *                tag's NDEF file, every block of a Classic card). None for tags whose
 *                data cannot be read (secure cards).
 *   <stem>.json  what it is:
 *     {"name": "Office door", "kind": "T2", "type": "NTAG215", "tech": "A",
 *      "uid": "04A1B2C3D4E5F6", "atqa": "4400", "sak": "00", "ats": "0578808000",
 *      "version": "0004040201001103", "signature": "...", "unit": 4, "units": 135,
 *      "size": 540, "partial": false, "known": "ff...", "ndef": ["Link: https://..."],
 *      "saved": "2026-11-24T10:00:00Z"}
 *   Hex strings are bytes as received. "known" (only when "partial") is a bitmap of the
 *   pages/blocks that were read, unit 0 in the first byte's low bit. "ndef" is a readable
 *   summary for people and PCs; it is ignored when loading. Unknown keys are ignored.
 *
 * The stem is the name with characters other than letters, digits, space, '-' and '_'
 * left out.
 */
#ifndef PDA_OS_NFC_FILE_H
#define PDA_OS_NFC_FILE_H

#include <stdbool.h>

#include "os/fs.h"
#include "os/nfc_tag.h"

#define NFC_DIR FS_DATA_DIR "/nfc"

/* The file stem for a name; false if nothing usable is left. */
bool nfc_file_stem(const char *name, char *out, int cap);
bool nfc_file_exists(const char *name);
/* Saves the tag as `name` (stamping t->name and t->saved). 0 or HAL_FS_E*. */
int nfc_file_save(nfc_tag_t *t, const char *name);
/* Loads the tag saved under this stem. 0 or HAL_FS_E* (HAL_FS_EINVAL: damaged). */
int nfc_file_load(nfc_tag_t *t, const char *stem);
int nfc_file_remove(const char *stem);
/* Calls fn for each saved tag's stem (in no particular order). How many, or HAL_FS_E*. */
int nfc_file_list(void (*fn)(void *ctx, const char *stem), void *ctx);

#endif
