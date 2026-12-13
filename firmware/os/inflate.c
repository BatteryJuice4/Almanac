/*
 * inflate.c — DEFLATE decompression (inflate.h), from RFC 1951.
 *
 * Codes of up to 9 bits (nearly all of them) are looked up by the next bits of the input;
 * longer ones are decoded canonically a bit at a time (a count of codes per length and the
 * symbols in code order).
 */
#include "os/inflate.h"

#include <setjmp.h>
#include <string.h>

#define MAXBITS 15
#define MASK    (INFLATE_WINDOW - 1u)
#define LBITS   9 /* lfast, dfast */
#define DBITS   8

/* Errors unwind through longjmp: the decoder's helpers stay simple. */
typedef struct {
    inflate_t *z;
    jmp_buf fail;
} ctx_t;

static void stop(ctx_t *c, int err)
{
    longjmp(c->fail, -err);
}

/* The next piece of input; false at its end. */
static bool more(inflate_t *z)
{
    if (z->ended)
        return false;
    int n = z->read(z->read_ctx, z->in, (int)sizeof(z->in));
    z->in_n = n <= 0 ? 0 : n > (int)sizeof(z->in) ? (int)sizeof(z->in) : n;
    z->in_pos = 0;
    z->ended = n <= 0;
    return !z->ended;
}

/* Tops the bits up to 25 or more; fewer only at the end of the input (the bits above
 * z->nbits are 0). So the decoder may look ahead, and take() finds out if it went too far. */
static inline void refill(inflate_t *z)
{
    while (z->nbits <= 24) {
        if (z->in_pos == z->in_n && !more(z))
            return;
        z->bits |= (uint32_t)z->in[z->in_pos++] << z->nbits;
        z->nbits += 8;
    }
}

static inline void take(ctx_t *c, int n)
{
    inflate_t *z = c->z;
    if (n > z->nbits)
        stop(c, INFLATE_EINPUT);
    z->bits >>= n;
    z->nbits -= n;
}

/* n: up to 16 */
static inline uint32_t getbits(ctx_t *c, int n)
{
    inflate_t *z = c->z;
    if (z->nbits < n)
        refill(z);
    uint32_t v = z->bits & ((1u << n) - 1u);
    take(c, n);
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

/* Builds count/sym and the 2^bits entries of fast (symbol << 4 | length; 0: a longer code or
 * none) from code lengths. Returns false for an over-full code (an
 * incomplete one is allowed: its unused codes fail when met). */
static bool build(uint16_t *count, uint16_t *sym, uint16_t *fast, int bits, const uint8_t *len, int n)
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
    memset(fast, 0, sizeof(uint16_t) << bits);
    unsigned code = 0;
    for (int l = 1, i = 0; l <= bits; l++, code <<= 1) {
        for (int k = 0; k < count[l]; k++, i++, code++) {
            unsigned r = 0; /* codes come first bit first: turned round */
            for (int b = 0; b < l; b++)
                r |= (code >> b & 1u) << (l - 1 - b);
            for (; r < 1u << bits; r += 1u << l)
                fast[r] = (uint16_t)(sym[i] << 4 | l);
        }
    }
    return true;
}

/* A code too long for the fast table, or none. */
static int decode_long(ctx_t *c, const uint16_t *count, const uint16_t *sym)
{
    const inflate_t *z = c->z;
    int code = 0, first = 0, index = 0;
    for (int l = 1; l <= MAXBITS; l++) {
        if (l > z->nbits)
            stop(c, INFLATE_EINPUT);
        code |= (int)(z->bits >> (l - 1) & 1u);
        int n = count[l];
        if (code - n < first) {
            take(c, l);
            return sym[index + (code - first)];
        }
        index += n;
        first += n;
        first <<= 1;
        code <<= 1;
    }
    stop(c, INFLATE_EDATA); /* a code no symbol has */
    return -1;
}

static inline int decode(ctx_t *c, const uint16_t *count, const uint16_t *sym, const uint16_t *fast,
                         int bits)
{
    inflate_t *z = c->z;
    if (z->nbits < MAXBITS)
        refill(z);
    unsigned e = fast[z->bits & ((1u << bits) - 1u)];
    if (e) {
        take(c, (int)(e & 15u));
        return (int)(e >> 4);
    }
    return decode_long(c, count, sym);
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

/* len bytes from dist back. The window goes out each time it is full, so `flushed` is
 * a multiple of its size and a piece never goes past its end. */
static void copy(ctx_t *c, uint32_t len, uint32_t dist)
{
    inflate_t *z = c->z;
    while (len) {
        uint32_t to = z->out & MASK, from = (z->out - dist) & MASK;
        uint32_t n = INFLATE_WINDOW - (to > from ? to : from);
        n = n < len ? n : len;
        uint8_t *d = z->win + to;
        const uint8_t *s = z->win + from;
        if (n >= 16 && (to > from ? to - from : from - to) >= n)
            memcpy(d, s, n);
        else /* the two may overlap: then the bytes just written repeat */
            for (uint32_t i = 0; i < n; i++)
                d[i] = s[i];
        z->out += n;
        len -= n;
        if (!(z->out & MASK))
            flush(c);
    }
}

static void codes(ctx_t *c)
{
    inflate_t *z = c->z;
    for (;;) {
        int s = decode(c, z->lcount, z->lsym, z->lfast, LBITS);
        if (s < 256) {
            z->win[z->out++ & MASK] = (uint8_t)s;
            if (!(z->out & MASK))
                flush(c);
        } else if (s == 256) {
            return;
        } else {
            s -= 257;
            if (s >= 29)
                stop(c, INFLATE_EDATA);
            uint32_t len = s_lbase[s] + getbits(c, s_lext[s]);
            int d = decode(c, z->dcount, z->dsym, z->dfast, DBITS);
            if (d >= 30)
                stop(c, INFLATE_EDATA);
            uint32_t dist = s_dbase[d] + getbits(c, s_dext[d]);
            if (dist > z->out || dist > INFLATE_WINDOW)
                stop(c, INFLATE_EDATA); /* before the start */
            copy(c, len, dist);
        }
    }
}

static void stored(ctx_t *c)
{
    inflate_t *z = c->z;
    take(c, z->nbits & 7); /* to a byte boundary */
    unsigned len = getbits(c, 16);
    unsigned nlen = getbits(c, 16);
    if (len != (~nlen & 0xFFFFu))
        stop(c, INFLATE_EDATA);
    while (len) {
        uint32_t to = z->out & MASK, n = 1;
        if (z->nbits) { /* bytes already taken in */
            z->win[to] = (uint8_t)getbits(c, 8);
        } else {
            if (z->in_pos == z->in_n && !more(z))
                stop(c, INFLATE_EINPUT);
            n = (uint32_t)(z->in_n - z->in_pos);
            n = n < len ? n : len;
            n = n < INFLATE_WINDOW - to ? n : INFLATE_WINDOW - to;
            memcpy(z->win + to, z->in + z->in_pos, n);
            z->in_pos += (int)n;
        }
        z->out += n;
        len -= n;
        if (!(z->out & MASK))
            flush(c);
    }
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
    build(z->lcount, z->lsym, z->lfast, LBITS, len, 288);
    for (s = 0; s < 30; s++)
        len[s] = 5;
    build(z->dcount, z->dsym, z->dfast, DBITS, len, 30);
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
    if (!build(z->lcount, z->lsym, z->lfast, LBITS, len, 19))
        stop(c, INFLATE_EDATA);
    int i = 0;
    while (i < nlen + ndist) {
        int s = decode(c, z->lcount, z->lsym, z->lfast, LBITS);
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
    if (!build(z->lcount, z->lsym, z->lfast, LBITS, len, nlen) || !build(z->dcount, z->dsym, z->dfast, DBITS, len + nlen, ndist))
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
    z->ended = false;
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
