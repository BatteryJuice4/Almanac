/*
 * nfc_read.h — reading and writing tags through hal_nfc_*: finds what a tag is, reads
 * all of it that can be read, writes NDEF data or a copy of a saved tag onto it.
 * Blocking (a tag takes tens to hundreds of ms); call from the UI after a timer's poll.
 */
#ifndef PDA_OS_NFC_READ_H
#define PDA_OS_NFC_READ_H

#include <stdint.h>

#include "os/nfc_tag.h"

enum {
    NFC_E_NONE = 0,    /* no tag in the field */
    NFC_E_LOST = -10,  /* the tag went away (or stopped answering) part way */
    NFC_E_TYPE = -11,  /* this kind of tag cannot be written (or not like this) */
    NFC_E_FULL = -12,  /* the data does not fit on the tag */
    NFC_E_LOCKED = -13 /* the tag is read-only */
};

/* Looks for a tag once; if there is one, reads it into *t. 1 if a tag was read (check
 * t->partial), NFC_E_NONE, or NFC_E_* / HAL_NFC_E_*. */
int nfc_read(nfc_tag_t *t);
/* Writes an NDEF message onto the tag in the field (Type 2 or 4). 1 when written. */
int nfc_write_ndef(const uint8_t *msg, uint32_t len);
/* Writes a saved tag's data onto the tag in the field: page by page onto a Type 2 tag
 * from a Type 2 tag (the ID and settings pages are left alone), otherwise its NDEF
 * message. 1 when written. */
int nfc_write_copy(const nfc_tag_t *src);
/* For people: what went wrong. */
const char *nfc_error_text(int rc);

#endif
