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

#define BLOCK 65535u /* the most a stored block holds */

typedef struct {
    chunk_t *c;
    uint32_t a, b;     /* Adler-32 */
    uint32_t left;     /* raw bytes still to come */
    uint32_t in_block; /* room left in the current stored block */
} zs_t;

/* Raw bytes into the stored blocks, starting a block where one is full. */
static void emit(zs_t *z, const uint8_t *data, uint32_t len)
{
    while (len > 0) {
        if (z->in_block == 0) {
            uint32_t n = z->left < BLOCK ? z->left : BLOCK;
            uint8_t bh[5] = {z->left <= BLOCK ? 1 : 0, (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)~n,
                             (uint8_t)(~n >> 8)};
            put(z->c, bh, 5);
            z->in_block = n;
        }
        uint32_t k = len < z->in_block ? len : z->in_block;
        put(z->c, data, (int)k);
        for (uint32_t i = 0; i < k; i++) {
            z->a = (z->a + data[i]) % 65521;
            z->b = (z->b + z->a) % 65521;
        }
        data += k;
        len -= k;
        z->in_block -= k;
        z->left -= k;
    }
}

int png_write_indexed(const char *path, int w, int h, const uint8_t *palette, int n,
                      const char *const *texts, int ntext, png_row_fn fn, void *ctx, uint8_t *row)
{
    if (w <= 0 || h <= 0 || n < 1 || n > 256) {
        return HAL_FS_EINVAL;
    }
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
                        8,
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
    /* zlib: header, stored blocks of up to 65535 bytes, Adler-32 */
    uint32_t raw = (uint32_t)h * (uint32_t)(w + 1);
    uint32_t blocks = (raw + BLOCK - 1) / BLOCK;
    begin(&c, &fw, "IDAT", 2 + 5 * blocks + raw + 4);
    static const uint8_t ZHDR[2] = {0x78, 0x01};
    put(&c, ZHDR, 2);
    zs_t z = {&c, 1, 0, raw, 0};
    static const uint8_t FILTER = 0; /* each row starts with filter "none" */
    for (int y = 0; y < h; y++) {
        fn(ctx, y, row);
        emit(&z, &FILTER, 1);
        emit(&z, row, (uint32_t)w);
    }
    uint32_t a = z.a, b = z.b;
    uint8_t ad[4] = {(uint8_t)(b >> 8), (uint8_t)b, (uint8_t)(a >> 8), (uint8_t)a};
    put(&c, ad, 4);
    end(&c);
    begin(&c, &fw, "IEND", 0);
    end(&c);
    return fs_writer_commit(&fw);
}
