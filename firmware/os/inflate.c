/*
 * inflate.c — DEFLATE decompression (inflate.h), from RFC 1951.
 *
 * Huffman codes are decoded canonically a bit at a time (a count of codes per length and
 * the symbols in code order), which needs only small tables and is quick enough for books:
 * a few MB/s on the RP2350.
 */
#include "os/inflate.h"

#include <setjmp.h>
#include <string.h>

#define MAXBITS 15
#define MASK    (INFLATE_WINDOW - 1u)

/* Errors unwind through longjmp: the decoder's helpers stay simple. */
typedef struct {
    inflate_t *z;
    jmp_buf fail;
} ctx_t;

static void stop(ctx_t *c, int err)
{
    longjmp(c->fail, -err);
}

static int next_byte(ctx_t *c)
{
    inflate_t *z = c->z;
    if (z->in_pos == z->in_n) {
        int n = z->read(z->read_ctx, z->in, (int)sizeof(z->in));
        if (n <= 0)
            stop(c, INFLATE_EINPUT);
        z->in_n = n > (int)sizeof(z->in) ? (int)sizeof(z->in) : n;
        z->in_pos = 0;
    }
    return z->in[z->in_pos++];
}

static uint32_t getbits(ctx_t *c, int n)
{
    inflate_t *z = c->z;
    while (z->nbits < n) {
        z->bits |= (uint32_t)next_byte(c) << z->nbits;
        z->nbits += 8;
    }
    uint32_t v = z->bits & ((1u << n) - 1u);
    z->bits >>= n;
    z->nbits -= n;
    return v;
}

static void flush(ctx_t *c)
{
    inflate_t *z = c->z;
    while (z->flushed < z->out) {
        uint32_t from = z->flushed & MASK;
        uint32_t n = z->out - z->flushed;
        if (n > INFLATE_WINDOW - from)
            n = INFLATE_WINDOW - from;
        if (z->write(z->write_ctx, z->win + from, (int)n) < 0)
            stop(c, INFLATE_ESTOP);
        z->flushed += n;
    }
}

static void put(ctx_t *c, uint8_t b)
{
    inflate_t *z = c->z;
    z->win[z->out & MASK] = b;
    z->out++;
    if (z->out - z->flushed == INFLATE_WINDOW)
        flush(c);
}

/* Builds count/sym from code lengths. Returns false for an over-full code (an
 * incomplete one is allowed: its unused codes fail when met). */
static bool build(uint16_t *count, uint16_t *sym, const uint8_t *len, int n)
{
    uint16_t offs[MAXBITS + 1];
    memset(count, 0, sizeof(uint16_t) * (MAXBITS + 1));
    for (int s = 0; s < n; s++)
        count[len[s]]++;
    count[0] = 0;
    int left = 1;
    for (int l = 1; l <= MAXBITS; l++) {
        left <<= 1;
        left -= count[l];
        if (left < 0)
            return false;
    }
    offs[1] = 0;
    for (int l = 1; l < MAXBITS; l++)
        offs[l + 1] = (uint16_t)(offs[l] + count[l]);
    for (int s = 0; s < n; s++)
        if (len[s])
            sym[offs[len[s]]++] = (uint16_t)s;
    return true;
}

static int decode(ctx_t *c, const uint16_t *count, const uint16_t *sym)
{
    int code = 0, first = 0, index = 0;
    for (int l = 1; l <= MAXBITS; l++) {
        code |= (int)getbits(c, 1);
        int n = count[l];
        if (code - n < first)
            return sym[index + (code - first)];
        index += n;
        first += n;
        first <<= 1;
        code <<= 1;
    }
    stop(c, INFLATE_EDATA); /* a code no symbol has */
    return -1;
}

static const uint16_t s_lbase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                     31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t s_lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                   2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t s_dbase[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                                     33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                                     1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
static const uint8_t s_dext[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                   6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static void codes(ctx_t *c)
{
    inflate_t *z = c->z;
    for (;;) {
        int s = decode(c, z->lcount, z->lsym);
        if (s < 256) {
            put(c, (uint8_t)s);
        } else if (s == 256) {
            return;
        } else {
            s -= 257;
            if (s >= 29)
                stop(c, INFLATE_EDATA);
            uint32_t len = s_lbase[s] + getbits(c, s_lext[s]);
            int d = decode(c, z->dcount, z->dsym);
            if (d >= 30)
                stop(c, INFLATE_EDATA);
            uint32_t dist = s_dbase[d] + getbits(c, s_dext[d]);
            if (dist > z->out || dist > INFLATE_WINDOW)
                stop(c, INFLATE_EDATA); /* before the start */
            while (len--)
                put(c, z->win[(z->out - dist) & MASK]);
        }
    }
}

static void stored(ctx_t *c)
{
    inflate_t *z = c->z;
    z->bits = 0; /* to a byte boundary: fewer than 8 bits are ever held */
    z->nbits = 0;
    unsigned len = (unsigned)next_byte(c);
    len |= (unsigned)next_byte(c) << 8;
    unsigned nlen = (unsigned)next_byte(c);
    nlen |= (unsigned)next_byte(c) << 8;
    if (len != (~nlen & 0xFFFFu))
        stop(c, INFLATE_EDATA);
    while (len--)
        put(c, (uint8_t)next_byte(c));
}

static void fixed(ctx_t *c)
{
    inflate_t *z = c->z;
    uint8_t len[288];
    int s = 0;
    for (; s < 144; s++)
        len[s] = 8;
    for (; s < 256; s++)
        len[s] = 9;
    for (; s < 280; s++)
        len[s] = 7;
    for (; s < 288; s++)
        len[s] = 8;
    build(z->lcount, z->lsym, len, 288);
    for (s = 0; s < 30; s++)
        len[s] = 5;
    build(z->dcount, z->dsym, len, 30);
    codes(c);
}

static void dynamic(ctx_t *c)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    inflate_t *z = c->z;
    uint8_t len[288 + 32];
    int nlen = (int)getbits(c, 5) + 257;
    int ndist = (int)getbits(c, 5) + 1;
    int ncode = (int)getbits(c, 4) + 4;
    if (nlen > 286 || ndist > 30)
        stop(c, INFLATE_EDATA);
    memset(len, 0, 19);
    for (int i = 0; i < ncode; i++)
        len[order[i]] = (uint8_t)getbits(c, 3);
    /* the code-length code, in the literal tables for now */
    if (!build(z->lcount, z->lsym, len, 19))
        stop(c, INFLATE_EDATA);
    int i = 0;
    while (i < nlen + ndist) {
        int s = decode(c, z->lcount, z->lsym);
        if (s < 16) {
            len[i++] = (uint8_t)s;
            continue;
        }
        uint8_t v = 0;
        int rep;
        if (s == 16) {
            if (i == 0)
                stop(c, INFLATE_EDATA);
            v = len[i - 1];
            rep = 3 + (int)getbits(c, 2);
        } else if (s == 17) {
            rep = 3 + (int)getbits(c, 3);
        } else {
            rep = 11 + (int)getbits(c, 7);
        }
        if (i + rep > nlen + ndist)
            stop(c, INFLATE_EDATA);
        while (rep--)
            len[i++] = v;
    }
    if (len[256] == 0) /* no end-of-block code */
        stop(c, INFLATE_EDATA);
    if (!build(z->lcount, z->lsym, len, nlen) || !build(z->dcount, z->dsym, len + nlen, ndist))
        stop(c, INFLATE_EDATA);
    codes(c);
}

int inflate_run(inflate_t *z)
{
    ctx_t c;
    c.z = z;
    z->in_pos = z->in_n = 0;
    z->bits = 0;
    z->nbits = 0;
    z->out = z->flushed = 0;
    int err = setjmp(c.fail);
    if (err)
        return -err;
    int last;
    do {
        last = (int)getbits(&c, 1);
        switch (getbits(&c, 2)) {
        case 0: stored(&c); break;
        case 1: fixed(&c); break;
        case 2: dynamic(&c); break;
        default: stop(&c, INFLATE_EDATA);
        }
    } while (!last);
    flush(&c);
    return INFLATE_OK;
}
