/*
 * inflate.h — DEFLATE decompression (RFC 1951, raw: no zlib or gzip header), streaming:
 * input is pulled through a read callback and output pushed through a write callback, so
 * entries of any size go through a fixed 32 KB window (ZIP files: os/zip.h; EPUB books).
 *
 * Our own code, written from the RFC. Corrupt input returns an error, never reads or
 * writes out of bounds.
 */
#ifndef PDA_OS_INFLATE_H
#define PDA_OS_INFLATE_H

#include <stdbool.h>
#include <stdint.h>

#define INFLATE_WINDOW 32768u

enum {
    INFLATE_OK = 0,
    INFLATE_EDATA = -1,  /* not valid DEFLATE data */
    INFLATE_EINPUT = -2, /* the input ended early, or the read callback failed */
    INFLATE_ESTOP = -3,  /* the write callback said stop */
};

/* Bytes into buf (at most cap): returns the count, 0 at the end, < 0 on an error. */
typedef int (*inflate_read_fn)(void *ctx, uint8_t *buf, int cap);
/* n bytes of output; returns 0 to go on, < 0 to stop. */
typedef int (*inflate_write_fn)(void *ctx, const uint8_t *data, int n);

typedef struct {
    inflate_read_fn read;
    void *read_ctx;
    inflate_write_fn write;
    void *write_ctx;
    /* the rest is the decoder's */
    uint8_t in[512];
    int in_pos, in_n;
    uint32_t bits;
    int nbits;
    uint32_t out;     /* bytes produced */
    uint32_t flushed; /* bytes passed to write */
    uint16_t lcount[16], lsym[288];
    uint16_t dcount[16], dsym[32];
    uint16_t lfast[512], dfast[256]; /* codes of up to 9 and 8 bits, by the next bits */
    bool ended;                      /* the read callback has no more */
    uint8_t win[INFLATE_WINDOW];
} inflate_t;

/* Decompresses the whole stream (set read, write and their contexts first; about 36 KB:
 * keep it off the stack). Returns INFLATE_OK or an error; z->out is the size produced. */
int inflate_run(inflate_t *z);

#endif
