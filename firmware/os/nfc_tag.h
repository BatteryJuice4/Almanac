/*
 * nfc_tag.h — an NFC tag as the device knows it: read from a tag, saved on the card, or
 * acted as (os/nfc_emu.h). No UI code; memory comes from the caller (it is about 9 KB:
 * use the app heap).
 *
 * Kinds and what can be done with them:
 *   NFC_K_T2      NTAG / Ultralight (NFC Forum Type 2): read, write, save, act as.
 *   NFC_K_T4      an ISO-DEP tag holding NDEF (Type 4): read, write, save, act as.
 *   NFC_K_CLASSIC MIFARE Classic: sectors read with known keys (later).
 *   NFC_K_SECURE  ISO-DEP cards with secrets (payment, DESFire...): type and ID only.
 *   NFC_K_F, NFC_K_V  FeliCa and ISO 15693: type and ID for now.
 *
 * Memory (`mem`, `size` bytes): T2: every page from page 0 (4 bytes each); T4: the NDEF
 * file (2-byte length, then the message); Classic: every block (16 bytes each).
 */
#ifndef PDA_OS_NFC_TAG_H
#define PDA_OS_NFC_TAG_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

#define NFC_MEM_MAX   8192
#define NFC_UNITS_MAX 1024 /* pages or blocks (known bitmap) */
#define NFC_NAME_MAX  32   /* a saved tag's name, with its NUL */

typedef enum {
    NFC_K_UNKNOWN = 0,
    NFC_K_T2,
    NFC_K_T4,
    NFC_K_CLASSIC,
    NFC_K_SECURE,
    NFC_K_F,
    NFC_K_V,
} nfc_kind_t;

typedef struct {
    nfc_kind_t kind;
    char model[24]; /* "NTAG215", "Type 4 tag", "Payment card" ... */
    hal_nfc_target_t id;
    uint8_t ats_len;
    uint8_t ats[32];    /* ISO-DEP: the answer to RATS */
    uint8_t version[8]; /* T2: GET_VERSION */
    uint8_t sig[32];    /* T2: READ_SIG (the maker's signature over the ID) */
    bool has_version, has_sig;
    bool partial; /* some pages/blocks could not be read (see `known`) */
    uint16_t unit;  /* bytes per page/block: 4 (T2), 16 (Classic), 1 (T4) */
    uint16_t units; /* pages/blocks the tag has */
    uint32_t size;  /* bytes of mem in use */
    uint8_t known[NFC_UNITS_MAX / 8];
    uint8_t mem[NFC_MEM_MAX];
    char name[NFC_NAME_MAX];
    int64_t saved; /* when saved (UTC seconds), 0 if not */
} nfc_tag_t;

void nfc_tag_clear(nfc_tag_t *t);
/* True if the device can act as this tag (nfc_emu). */
bool nfc_tag_can_emulate(const nfc_tag_t *t);
/* True if this tag's data can be written onto another tag. */
bool nfc_tag_can_write(const nfc_tag_t *t);
/* The NDEF message in the tag's memory (T2: its NDEF TLV; T4: the file). False if none. */
bool nfc_tag_ndef(const nfc_tag_t *t, const uint8_t **msg, uint32_t *len);
/* The ID as hex ("04:A1:B2..."). */
void nfc_tag_uid_text(const nfc_tag_t *t, char *out, int cap);
const char *nfc_kind_name(nfc_kind_t k);

bool nfc_tag_known(const nfc_tag_t *t, int unit);
void nfc_tag_set_known(nfc_tag_t *t, int unit, bool on);

/* T2 models (from GET_VERSION): pages the tag has, or 0 if unknown. */
int nfc_t2_pages(const uint8_t version[8], char *model, int cap);

#endif
