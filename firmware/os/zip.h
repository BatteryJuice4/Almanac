/*
 * zip.h — reading files out of a ZIP archive on the card (EPUB books are ZIP files).
 *
 * The archive's central directory (its list of files) is read once into a buffer the
 * caller gives; entries are then found by name and extracted, stored or DEFLATE-compressed
 * (os/inflate.h), with their CRC-32 checked. Not supported: ZIP64 (over 4 GB or 65,535
 * files), encryption, other compression methods.
 */
#ifndef PDA_OS_ZIP_H
#define PDA_OS_ZIP_H

#include <stdbool.h>
#include <stdint.h>

#include "os/inflate.h"

enum {
    ZIP_OK = 0,
    ZIP_EOPEN = -10,   /* the file could not be opened or read */
    ZIP_EFORMAT = -11, /* not a ZIP file, or a damaged one */
    ZIP_EBIG = -12,    /* its directory does not fit the buffer */
    ZIP_EMETHOD = -13, /* encrypted, or compressed in a way we cannot read */
    ZIP_ECRC = -14,    /* the data does not match its checksum */
    /* or an INFLATE_E* code */
};

typedef struct {
    int fd;
    uint8_t *dir; /* the central directory */
    uint32_t dir_n;
    uint32_t count; /* entries */
} zip_t;

typedef struct {
    const char *name; /* in the directory buffer, not NUL-terminated */
    int name_n;
    uint16_t method, flags;
    uint32_t crc, csize, usize, offset;
} zip_entry_t;

/* Opens `path` and reads its directory into buf (cap bytes; ~70 KB is plenty for a book:
 * the end of the file is searched in it too, so at least 65,557 bytes or the file's size). */
int zip_open(zip_t *z, const char *path, uint8_t *buf, uint32_t cap);
void zip_close(zip_t *z);

/* The entry after *pos (start with *pos = 0). False at the end. */
bool zip_next(const zip_t *z, uint32_t *pos, zip_entry_t *e);
/* The entry with this exact name. */
bool zip_find(const zip_t *z, const char *name, zip_entry_t *e);

/* Extracts an entry through write (inflate_write_fn). work is only used for compressed
 * entries. Returns ZIP_OK or an error. */
int zip_extract(zip_t *z, const zip_entry_t *e, inflate_t *work, inflate_write_fn write, void *ctx);

#endif
