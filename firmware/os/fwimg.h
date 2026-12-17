/*
 * fwimg.h — firmware update files (docs/firmware-update.md "The update file"), made on a PC by
 * tools/mkfwu.py and checked here before anything is written to the flash.
 *
 *   NAME.fwu   "AFWU", the manifest's length (4 bytes, little-endian), an Ed25519 signature
 *              of the manifest (64 bytes), the manifest (JSON), then the image itself
 *   NAME.fwh   the same without the image: what a device fetches to see what is new
 *
 * The manifest: {"device": "rev0-8", "version": "...", "build": 470, "size": BYTES,
 * "sha512": "128 hex digits of the image", "file": "NAME.fwu", "date": "YYYY-MM-DD",
 * "notes": "what is new"}. Only the manifest is signed; it holds the image's SHA-512.
 */
#ifndef PDA_OS_FWIMG_H
#define PDA_OS_FWIMG_H

#include <stdbool.h>
#include <stdint.h>

#define FWIMG_FIXED        72   /* magic, length, signature */
#define FWIMG_MANIFEST_MAX 4096
#define FWIMG_HEAD_MAX     (FWIMG_FIXED + FWIMG_MANIFEST_MAX)

enum {
    FWIMG_OK = 0,
    FWIMG_E_FORMAT = -1,    /* not an update file, or its manifest is not understood */
    FWIMG_E_SIGNATURE = -2, /* not signed by the key this firmware trusts */
    FWIMG_E_NOKEY = -3,     /* this firmware was built without an update key */
};

typedef struct {
    char device[24];
    char version[48];
    char file[96];
    char date[12];
    char notes[600];
    uint32_t build, size;
    uint8_t sha512[64];
} fwimg_manifest_t;

/* The header's whole length (FWIMG_FIXED + the manifest) from its first 8 bytes; -1 if they
 * are not an update file's. */
int fwimg_head_len(const uint8_t first[8]);

/* Checks a header (FWIMG_FIXED + manifest bytes, `len` of them) against `key` (NULL: none)
 * and reads its manifest into m. FWIMG_OK or FWIMG_E_*. */
int fwimg_check(const uint8_t *head, int len, const uint8_t *key, fwimg_manifest_t *m);

/* The trusted key built in (CMake PDA_UPDATE_KEY, 64 hex digits); NULL if none. */
const uint8_t *fwimg_key(void);

#endif
