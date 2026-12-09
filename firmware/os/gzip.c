/*
 * gzip.c — gzip members (gzip.h).
 */
#include "os/gzip.h"

#include <string.h>

#include "os/crc32.h"

typedef struct {
    const uint8_t *p;
    int left;
    inflate_write_fn write;
    void *ctx;
    uint32_t crc;
} gz_t;

static int gz_read(void *ctx, uint8_t *buf, int cap)
{
    gz_t *g = ctx;
    int n = g->left < cap ? g->left : cap;
    memcpy(buf, g->p, (size_t)n);
    g->p += n;
    g->left -= n;
    return n;
}

static int gz_write(void *ctx, const uint8_t *data, int n)
{
    gz_t *g = ctx;
    g->crc = crc32_update(g->crc, data, n);
    return g->write(g->ctx, data, n);
}

int gzip_unpack(const uint8_t *in, int n, inflate_t *z, inflate_write_fn write, void *ctx)
{
    enum { FHCRC = 2, FEXTRA = 4, FNAME = 8, FCOMMENT = 16 };
    if (n < 18 || in[0] != 0x1F || in[1] != 0x8B || in[2] != 8 || (in[3] & 0xE0)) {
        return GZIP_EFORMAT;
    }
    int flg = in[3], pos = 10;
    if (flg & FEXTRA) {
        if (pos + 2 > n) {
            return GZIP_EFORMAT;
        }
        pos += 2 + (in[pos] | in[pos + 1] << 8);
    }
    for (int f = FNAME; f <= FCOMMENT; f <<= 1) {
        if (flg & f) {
            while (pos < n && in[pos]) {
                pos++;
            }
            pos++;
        }
    }
    if (flg & FHCRC) {
        pos += 2;
    }
    if (pos + 8 > n) {
        return GZIP_EFORMAT;
    }
    gz_t g = {in + pos, n - pos - 8, write, ctx, 0};
    z->read = gz_read;
    z->read_ctx = &g;
    z->write = gz_write;
    z->write_ctx = &g;
    int r = inflate_run(z);
    if (r == INFLATE_ESTOP) {
        return GZIP_ESTOP;
    }
    const uint8_t *t = in + n - 8;
    uint32_t crc = t[0] | t[1] << 8 | t[2] << 16 | (uint32_t)t[3] << 24;
    uint32_t size = t[4] | t[5] << 8 | t[6] << 16 | (uint32_t)t[7] << 24;
    if (r != INFLATE_OK || crc != g.crc || size != z->out) {
        return GZIP_EFORMAT;
    }
    return GZIP_OK;
}
