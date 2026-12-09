/*
 * gzip.h — unpacks a gzip member (RFC 1952) with os/inflate.c: an HTTP body sent with
 * "Content-Encoding: gzip" (os/appnet.c). The header's optional fields are skipped; the
 * CRC-32 and length at the end are checked.
 */
#ifndef PDA_OS_GZIP_H
#define PDA_OS_GZIP_H

#include <stdint.h>

#include "os/inflate.h"

enum {
    GZIP_OK = 0,
    GZIP_EFORMAT = -1, /* not gzip, damaged, or its check failed */
    GZIP_ESTOP = -2,   /* the write callback said stop (too big) */
};

/* Unpacks in[0..n) through z (about 34 KB, the caller's), handing the output to write
 * (inflate_write_fn: 0 to go on, < 0 to stop). Returns GZIP_OK or an error. */
int gzip_unpack(const uint8_t *in, int n, inflate_t *z, inflate_write_fn write, void *ctx);

#endif
