#include "os/png_write.h"

#include <string.h>

#include "hal.h"
#include "os/crc32.h"
#include "os/fs.h"

typedef struct {
    fs_writer_t *w;
    uint32_t crc;
} chunk_t;

static void put_be32(fs_writer_t *w, uint32_t v)
{
    char b[4] = {(char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v};
    fs_writer_put(w, b, 4);
}

static void begin(chunk_t *c, fs_writer_t *w, const char *type, uint32_t len)
{
    c->w = w;
    put_be32(w, len);
    fs_writer_put(w, type, 4);
    c->crc = crc32_update(0, type, 4);
}

static void put(chunk_t *c, const void *data, int len)
{
    fs_writer_put(c->w, data, len);
    c->crc = crc32_update(c->crc, data, len);
}

static void end(chunk_t *c)
{
    put_be32(c->w, c->crc);
}

/* ---- The picture's data: zlib, one fixed-Huffman deflate block (RFC 1951 3.2.6) --------- */
/* Only repeats of the byte before are looked for (distance 1): pictures of the screen, sketches
 * and inks are mostly long runs, which this makes a few bytes each, with no window to keep. */

#define OUT_MAX 512 /* compressed bytes put in one IDAT chunk */

typedef struct {
    fs_writer_t *w;
    uint8_t out[OUT_MAX];
    int on;
    uint32_t bits;
    int nbits;
    uint32_t a, b; /* Adler-32 */
    int since_mod; /* bytes since a and b were last taken mod 65521 */
    int prev;      /* the byte before (-1: none yet) */
    int run;       /* repeats of prev not yet written */
} zenc_t;

static void out_flush(zenc_t *z)
{
    if (z->on > 0) {
        chunk_t c;
        begin(&c, z->w, "IDAT", (uint32_t)z->on);
        put(&c, z->out, z->on);
        end(&c);
        z->on = 0;
    }
}

static void out_byte(zenc_t *z, uint8_t v)
{
    if (z->on == OUT_MAX) {
        out_flush(z);
    }
    z->out[z->on++] = v;
}

static void put_bits(zenc_t *z, uint32_t v, int n)
{
    z->bits |= v << z->nbits;
    z->nbits += n;
    while (z->nbits >= 8) {
        out_byte(z, (uint8_t)z->bits);
        z->bits >>= 8;
        z->nbits -= 8;
    }
}

/* A Huffman code: its bits go first-bit-first, the reverse of put_bits' order. */
static void put_code(zenc_t *z, uint32_t code, int len)
{
    uint32_t r = 0;
    for (int i = 0; i < len; i++) {
        r = r << 1 | ((code >> i) & 1);
    }
    put_bits(z, r, len);
}

static void put_sym(zenc_t *z, int s)
{
    if (s < 144) {
        put_code(z, 0x30u + (uint32_t)s, 8);
    } else if (s < 256) {
        put_code(z, 0x190u + (uint32_t)(s - 144), 9);
    } else if (s < 280) {
        put_code(z, (uint32_t)(s - 256), 7);
    } else {
        put_code(z, 0xC0u + (uint32_t)(s - 280), 8);
    }
}

/* len (3-258) bytes the same as the one before. */
static void put_repeat(zenc_t *z, int len)
{
    static const uint16_t BASE[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t EXTRA[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                      2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    int i = 28;
    while (BASE[i] > len) {
        i--;
    }
    put_sym(z, 257 + i);
    if (EXTRA[i]) {
        put_bits(z, (uint32_t)(len - BASE[i]), EXTRA[i]);
    }
    put_code(z, 0, 5); /* distance 1 */
}

static void run_flush(zenc_t *z)
{
    if (z->run >= 3) {
        put_repeat(z, z->run);
    } else {
        for (int i = 0; i < z->run; i++) {
            put_sym(z, z->prev);
        }
    }
    z->run = 0;
}

static void enc_bytes(zenc_t *z, const uint8_t *p, int n)
{
    uint32_t a = z->a, b = z->b;
    for (int i = 0; i < n; i++) {
        int c = p[i];
        a += (uint32_t)c;
        b += a;
        if (++z->since_mod == 5552) { /* the most before b could overflow */
            a %= 65521;
            b %= 65521;
            z->since_mod = 0;
        }
        if (c == z->prev) {
            if (++z->run == 258) {
                put_repeat(z, 258);
                z->run = 0;
            }
        } else {
            run_flush(z);
            put_sym(z, c);
            z->prev = c;
        }
    }
    z->a = a;
    z->b = b;
}

static void enc_begin(zenc_t *z, fs_writer_t *w)
{
    memset(z, 0, sizeof(*z));
    z->w = w;
    z->a = 1;
    z->prev = -1;
    out_byte(z, 0x78); /* zlib: deflate, 32 KB window */
    out_byte(z, 0x01);
    put_bits(z, 1, 1); /* the last block */
    put_bits(z, 1, 2); /* fixed codes */
}

static void enc_end(zenc_t *z)
{
    run_flush(z);
    put_sym(z, 256);
    if (z->nbits > 0) {
        put_bits(z, 0, 8 - z->nbits);
    }
    uint32_t a = z->a % 65521, b = z->b % 65521;
    out_byte(z, (uint8_t)(b >> 8));
    out_byte(z, (uint8_t)b);
    out_byte(z, (uint8_t)(a >> 8));
    out_byte(z, (uint8_t)a);
    out_flush(z);
}

/* Bits a pixel for n colours: 1, 2, 4 or 8. */
static int depth_for(int n)
{
    return n <= 2 ? 1 : n <= 4 ? 2 : n <= 16 ? 4 : 8;
}

/* w indexes packed in place, the first pixel in the high bits; returns the bytes. */
static int pack(uint8_t *row, int w, int depth)
{
    if (depth == 8) {
        return w;
    }
    int per = 8 / depth, k = 0;
    for (int x = 0; x < w; x += per) {
        unsigned acc = 0;
        for (int j = 0; j < per; j++) {
            acc = acc << depth | (x + j < w ? row[x + j] & ((1u << depth) - 1) : 0);
        }
        row[k++] = (uint8_t)acc;
    }
    return k;
}

int png_write_indexed(const char *path, int w, int h, const uint8_t *palette, int n,
                      const char *const *texts, int ntext, png_row_fn fn, void *ctx, uint8_t *row)
{
    if (w <= 0 || h <= 0 || n < 1 || n > 256) {
        return HAL_FS_EINVAL;
    }
    int depth = depth_for(n);
    fs_writer_t fw;
    if (fs_writer_open(&fw, path) < 0) {
        return HAL_FS_EIO;
    }
    static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    fs_writer_put(&fw, (const char *)SIG, 8);
    chunk_t c;
    uint8_t ihdr[13] = {(uint8_t)(w >> 24),
                        (uint8_t)(w >> 16),
                        (uint8_t)(w >> 8),
                        (uint8_t)w,
                        (uint8_t)(h >> 24),
                        (uint8_t)(h >> 16),
                        (uint8_t)(h >> 8),
                        (uint8_t)h,
                        (uint8_t)depth,
                        3,
                        0,
                        0,
                        0}; /* 8 bits, indexed */
    begin(&c, &fw, "IHDR", 13);
    put(&c, ihdr, 13);
    end(&c);
    begin(&c, &fw, "PLTE", (uint32_t)(3 * n));
    put(&c, palette, 3 * n);
    end(&c);
    for (int i = 0; i < ntext; i++) {
        const char *k = texts[2 * i], *v = texts[2 * i + 1];
        uint32_t kl = (uint32_t)strlen(k) + 1, vl = (uint32_t)strlen(v);
        begin(&c, &fw, "tEXt", kl + vl);
        put(&c, k, (int)kl); /* with its NUL separator */
        put(&c, v, (int)vl);
        end(&c);
    }
    zenc_t z;
    enc_begin(&z, &fw);
    static const uint8_t FILTER = 0; /* each row starts with filter "none" */
    for (int y = 0; y < h; y++) {
        fn(ctx, y, row);
        enc_bytes(&z, &FILTER, 1);
        enc_bytes(&z, row, pack(row, w, depth));
    }
    enc_end(&z);
    begin(&c, &fw, "IEND", 0);
    end(&c);
    return fs_writer_commit(&fw);
}
