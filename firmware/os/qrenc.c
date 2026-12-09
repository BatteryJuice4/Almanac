/*
 * qrenc.c — making QR codes (qrenc.h). The steps of ISO/IEC 18004: the data as a bit
 * stream, split into blocks with Reed-Solomon error correction, interleaved, placed in
 * the zigzag around the fixed patterns, masked, and the format (and version) bits added.
 */
#include "os/qrenc.h"

#include <string.h>

/* Error-correction codewords per block, and blocks, by level (L M Q H) and version. */
static const uint8_t ECC_PER_BLOCK[4][41] = {
    {0,  7,  10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28, 30, 28, 28,
     28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {0,  10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
     26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28},
    {0,  13, 22, 18, 26, 18, 24, 18, 22, 20, 24, 28, 26, 24, 20, 30, 24, 28, 28, 26, 30,
     28, 30, 30, 30, 30, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {0,  17, 28, 22, 16, 22, 28, 26, 26, 24, 28, 24, 28, 22, 24, 24, 30, 28, 28, 26, 28,
     30, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
};
static const uint8_t NUM_BLOCKS[4][41] = {
    {0, 1, 1, 1,  1,  1,  2,  2,  2,  2,  4,  4,  4,  4,  4,  6,  6,  6,  6,  7, 8,
     8, 9, 9, 10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24, 25},
    {0,  1,  1,  1,  2,  2,  4,  4,  4,  5,  5,  5,  8,  9,  9,  10, 10, 11, 13, 14, 16,
     17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49},
    {0,  1,  1,  2,  2,  4,  4,  6,  6,  8,  8,  8,  10, 12, 16, 12, 17, 16, 18, 21, 20,
     23, 23, 25, 27, 29, 34, 34, 35, 38, 40, 43, 45, 48, 51, 53, 56, 59, 62, 65, 68},
    {0,  1,  1,  2,  4,  4,  4,  5,  6,  8,  8,  11, 11, 16, 16, 18, 16, 19, 21, 25, 25,
     25, 34, 30, 32, 35, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63, 66, 70, 74, 77, 81},
};
static const uint8_t FORMAT_LEVEL[4] = {1, 0, 3, 2}; /* the level's two format bits */

/* Modules left for data and error correction once the fixed patterns are placed. */
static int raw_modules(int ver)
{
    int r = (16 * ver + 128) * ver + 64;
    if (ver >= 2) {
        int na = ver / 7 + 2;
        r -= (25 * na - 10) * na - 55;
        if (ver >= 7) {
            r -= 36;
        }
    }
    return r;
}

static int data_codewords(int ver, int lvl)
{
    return raw_modules(ver) / 8 - ECC_PER_BLOCK[lvl][ver] * NUM_BLOCKS[lvl][ver];
}

/* Bytes a version holds in byte mode: the mode (4 bits) and count (8 or 16) come first. */
static int byte_capacity(int ver, int lvl)
{
    int bits = data_codewords(ver, lvl) * 8 - 4 - (ver <= 9 ? 8 : 16);
    return bits / 8;
}

int qrenc_capacity(int level)
{
    return level < 0 || level > 3 ? 0 : byte_capacity(QRENC_MAX_VERSION, level);
}

/* ---- Reed-Solomon over GF(256), polynomial 0x11D ------------------------------------ */

static uint8_t gf_mul(uint8_t a, uint8_t b)
{
    unsigned r = 0;
    for (int i = 7; i >= 0; i--) {
        r = (r << 1) ^ ((r >> 7) * 0x11D);
        r ^= ((b >> i) & 1u) * a;
    }
    return (uint8_t)r;
}

/* The generator of degree n (coefficients from the highest power down, the leading 1
 * left out). */
static void rs_generator(int n, uint8_t *gen)
{
    memset(gen, 0, (size_t)n);
    gen[n - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            gen[j] = gf_mul(gen[j], root);
            if (j + 1 < n) {
                gen[j] ^= gen[j + 1];
            }
        }
        root = gf_mul(root, 0x02);
    }
}

static void rs_remainder(const uint8_t *data, int len, const uint8_t *gen, int n, uint8_t *out)
{
    memset(out, 0, (size_t)n);
    for (int i = 0; i < len; i++) {
        uint8_t f = data[i] ^ out[0];
        memmove(out, out + 1, (size_t)(n - 1));
        out[n - 1] = 0;
        for (int j = 0; j < n; j++) {
            out[j] ^= gf_mul(gen[j], f);
        }
    }
}

/* ---- The matrix ------------------------------------------------------------------------ */

typedef struct {
    int size;
    uint8_t *m;  /* dark modules (the result) */
    uint8_t *fn; /* modules that belong to a fixed pattern */
    int stride;
} grid_t;

static bool get(const uint8_t *b, const grid_t *g, int x, int y)
{
    return (b[y * g->stride + x / 8] >> (7 - x % 8)) & 1;
}

static void put(uint8_t *b, const grid_t *g, int x, int y, bool on)
{
    uint8_t bit = (uint8_t)(0x80 >> (x % 8));
    if (on) {
        b[y * g->stride + x / 8] |= bit;
    } else {
        b[y * g->stride + x / 8] &= (uint8_t)~bit;
    }
}

static void set_fn(grid_t *g, int x, int y, bool dark)
{
    if (x >= 0 && y >= 0 && x < g->size && y < g->size) {
        put(g->m, g, x, y, dark);
        put(g->fn, g, x, y, true);
    }
}

static void finder(grid_t *g, int cx, int cy)
{
    for (int dy = -4; dy <= 4; dy++) {
        for (int dx = -4; dx <= 4; dx++) {
            int d = dx < 0 ? -dx : dx, e = dy < 0 ? -dy : dy;
            int dist = d > e ? d : e; /* rings: dark 0-1, light 2, dark 3, light 4 */
            set_fn(g, cx + dx, cy + dy, dist != 2 && dist != 4);
        }
    }
}

static void alignment(grid_t *g, int cx, int cy)
{
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int d = dx < 0 ? -dx : dx, e = dy < 0 ? -dy : dy;
            set_fn(g, cx + dx, cy + dy, (d > e ? d : e) != 1);
        }
    }
}

/* The alignment patterns' centre positions (each axis); returns how many. */
static int align_positions(int ver, int size, int *pos)
{
    if (ver == 1) {
        return 0;
    }
    int n = ver / 7 + 2;
    int step = ver == 32 ? 26 : (ver * 4 + n * 2 + 1) / (n * 2 - 2) * 2;
    pos[0] = 6;
    for (int i = n - 1, p = size - 7; i >= 1; i--, p -= step) {
        pos[i] = p;
    }
    return n;
}

static void format_bits(grid_t *g, int lvl, int mask)
{
    int data = FORMAT_LEVEL[lvl] << 3 | mask;
    int rem = data;
    for (int i = 0; i < 10; i++) {
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    }
    int bits = (data << 10 | rem) ^ 0x5412;
    int s = g->size;
    for (int i = 0; i <= 5; i++) {
        set_fn(g, 8, i, (bits >> i) & 1);
    }
    set_fn(g, 8, 7, (bits >> 6) & 1);
    set_fn(g, 8, 8, (bits >> 7) & 1);
    set_fn(g, 7, 8, (bits >> 8) & 1);
    for (int i = 9; i < 15; i++) {
        set_fn(g, 14 - i, 8, (bits >> i) & 1);
    }
    for (int i = 0; i < 8; i++) {
        set_fn(g, s - 1 - i, 8, (bits >> i) & 1);
    }
    for (int i = 8; i < 15; i++) {
        set_fn(g, 8, s - 15 + i, (bits >> i) & 1);
    }
    set_fn(g, 8, s - 8, true); /* always dark */
}

static void version_bits(grid_t *g, int ver)
{
    if (ver < 7) {
        return;
    }
    int rem = ver;
    for (int i = 0; i < 12; i++) {
        rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    }
    long bits = (long)ver << 12 | rem;
    for (int i = 0; i < 18; i++) {
        bool b = (bits >> i) & 1;
        int a = g->size - 11 + i % 3, c = i / 3;
        set_fn(g, a, c, b);
        set_fn(g, c, a, b);
    }
}

static void fixed_patterns(grid_t *g, int ver)
{
    int s = g->size;
    for (int i = 0; i < s; i++) { /* timing */
        set_fn(g, 6, i, i % 2 == 0);
        set_fn(g, i, 6, i % 2 == 0);
    }
    finder(g, 3, 3);
    finder(g, s - 4, 3);
    finder(g, 3, s - 4);
    int pos[7];
    int n = align_positions(ver, s, pos);
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            bool corner = (i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0);
            if (!corner) {
                alignment(g, pos[i], pos[j]);
            }
        }
    }
    format_bits(g, 0, 0); /* reserves their places; written for real after masking */
    version_bits(g, ver);
}

static void place_data(grid_t *g, const uint8_t *cw, int n)
{
    int s = g->size, i = 0;
    for (int right = s - 1; right >= 1; right -= 2) {
        if (right == 6) {
            right = 5; /* the vertical timing line */
        }
        for (int vert = 0; vert < s; vert++) {
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                bool up = ((right + 1) & 2) == 0;
                int y = up ? s - 1 - vert : vert;
                if (!get(g->fn, g, x, y)) {
                    bool b = i < n * 8 && ((cw[i >> 3] >> (7 - (i & 7))) & 1);
                    put(g->m, g, x, y, b);
                    i++;
                }
            }
        }
    }
}

static bool mask_bit(int mask, int x, int y)
{
    switch (mask) {
    case 0:
        return (x + y) % 2 == 0;
    case 1:
        return y % 2 == 0;
    case 2:
        return x % 3 == 0;
    case 3:
        return (x + y) % 3 == 0;
    case 4:
        return (x / 3 + y / 2) % 2 == 0;
    case 5:
        return x * y % 2 + x * y % 3 == 0;
    case 6:
        return (x * y % 2 + x * y % 3) % 2 == 0;
    default:
        return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

static void apply_mask(grid_t *g, int mask) /* twice undoes it */
{
    for (int y = 0; y < g->size; y++) {
        for (int x = 0; x < g->size; x++) {
            if (!get(g->fn, g, x, y) && mask_bit(mask, x, y)) {
                put(g->m, g, x, y, !get(g->m, g, x, y));
            }
        }
    }
}

/* The standard's penalty: runs, 2 x 2 blocks, finder-like patterns, balance. */
static long penalty(const grid_t *g)
{
    int s = g->size;
    long p = 0;
    int dark = 0;
    for (int pass = 0; pass < 2; pass++) { /* rows, then columns */
        for (int a = 0; a < s; a++) {
            int run = 0;
            bool last = false;
            unsigned hist = 0; /* the last 11 modules, newest in bit 0 */
            for (int b = 0; b < s; b++) {
                bool v = pass ? get(g->m, g, a, b) : get(g->m, g, b, a);
                if (pass == 0 && v) {
                    dark++;
                }
                if (b > 0 && v == last) {
                    run++;
                    if (run == 5) {
                        p += 3;
                    } else if (run > 5) {
                        p++;
                    }
                } else {
                    run = 1;
                    last = v;
                }
                hist = ((hist << 1) | v) & 0x7FF;
                if (b >= 10 && (hist == 0x5D0 || hist == 0x05D)) { /* 1011101 by 4 light */
                    p += 40;
                }
            }
        }
    }
    for (int y = 0; y + 1 < s; y++) {
        for (int x = 0; x + 1 < s; x++) {
            bool v = get(g->m, g, x, y);
            if (v == get(g->m, g, x + 1, y) && v == get(g->m, g, x, y + 1) &&
                v == get(g->m, g, x + 1, y + 1)) {
                p += 3;
            }
        }
    }
    long total = (long)s * s;
    long k =
        ((dark * 20L - total * 10L) < 0 ? -(dark * 20L - total * 10L) : (dark * 20L - total * 10L));
    k = (k + total - 1) / total - 1;
    p += (k > 0 ? k : 0) * 10;
    return p;
}

int qrenc_make(const uint8_t *data, int len, int level, int min_version, uint8_t *out,
               uint8_t *work)
{
    if (level < 0 || level > 3 || len < 0 || (len && !data) || !out || !work) {
        return 0;
    }
    int ver = min_version < 1 ? 1 : min_version;
    while (ver <= QRENC_MAX_VERSION && byte_capacity(ver, level) < len) {
        ver++;
    }
    if (ver > QRENC_MAX_VERSION) {
        return 0;
    }
    /* the data codewords: mode, count, bytes, terminator, padding */
    int ndata = data_codewords(ver, level);
    /* work: [0, 4096) the data codewords (up to 2,956), later the fixed-pattern map (up to
     * 4,071); [4096, 7808) all codewords interleaved (up to 3,706); then the generator and
     * one block's error correction (30 each) */
    uint8_t *cw = work;
    uint8_t *all = work + 4096;
    uint8_t *gen = work + 7808;
    uint8_t *ecc = gen + 32;
    memset(cw, 0, (size_t)ndata);
    int bit = 0;
#define PUT(v, nb)                                                                                 \
    for (int k_ = (nb) - 1; k_ >= 0; k_--, bit++) {                                                \
        if (((v) >> k_) & 1) {                                                                     \
            cw[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7));                                          \
        }                                                                                          \
    }
    PUT(4, 4);
    PUT(len, ver <= 9 ? 8 : 16);
    for (int i = 0; i < len; i++) {
        PUT(data[i], 8);
    }
    int room = ndata * 8;
    int term = room - bit < 4 ? room - bit : 4;
    bit += term;
    bit = (bit + 7) & ~7;
    for (uint8_t pad = 0xEC; bit < room; pad ^= 0xEC ^ 0x11) {
        PUT(pad, 8);
    }
#undef PUT
    /* blocks with their error correction, interleaved */
    int nb = NUM_BLOCKS[level][ver], ne = ECC_PER_BLOCK[level][ver];
    int raw = raw_modules(ver) / 8;
    int nshort = nb - raw % nb, short_len = raw / nb; /* a short block's codewords */
    rs_generator(ne, gen);
    int n = 0;
    int dlen_max = short_len - ne + 1;
    for (int i = 0; i < dlen_max; i++) { /* data, a codeword from each block in turn */
        for (int b = 0, off = 0; b < nb; b++) {
            int dl = short_len - ne + (b >= nshort ? 1 : 0);
            if (i < dl) {
                all[n++] = cw[off + i];
            }
            off += dl;
        }
    }
    for (int b = 0, off = 0; b < nb; b++) { /* then the error correction, likewise */
        int dl = short_len - ne + (b >= nshort ? 1 : 0);
        rs_remainder(cw + off, dl, gen, ne, ecc);
        for (int i = 0; i < ne; i++) {
            all[n + i * nb + b] = ecc[i];
        }
        off += dl;
    }
    n += ne * nb;
    /* the matrix */
    grid_t g;
    g.size = ver * 4 + 17;
    g.stride = (g.size + 7) / 8;
    g.m = out;
    g.fn = cw; /* the data codewords are in `all` now: their room holds the map */
    memset(g.m, 0, (size_t)(g.stride * g.size));
    memset(g.fn, 0, (size_t)(g.stride * g.size));
    fixed_patterns(&g, ver);
    place_data(&g, all, n);
    long best = -1;
    int best_mask = 0;
    for (int mask = 0; mask < 8; mask++) {
        apply_mask(&g, mask);
        format_bits(&g, level, mask);
        long p = penalty(&g);
        if (best < 0 || p < best) {
            best = p;
            best_mask = mask;
        }
        apply_mask(&g, mask);
    }
    apply_mask(&g, best_mask);
    format_bits(&g, level, best_mask);
    return g.size;
}
