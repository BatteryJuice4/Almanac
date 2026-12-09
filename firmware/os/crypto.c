/* crypto.c — see crypto.h. */
#include "crypto.h"

#include <string.h>

#include "hal.h"

/* ---- Helpers ------------------------------------------------------------------------- */

void crypto_wipe(void *p, size_t len)
{
    volatile uint8_t *v = p;
    while (len--) {
        *v++ = 0;
    }
}

bool crypto_equal(const void *a, const void *b, size_t len)
{
    const uint8_t *x = a, *y = b;
    uint8_t d = 0;
    for (size_t i = 0; i < len; i++) {
        d |= x[i] ^ y[i];
    }
    return d == 0;
}

/* ---- HMAC-SHA-256 (RFC 2104) ------------------------------------------------------- */

void crypto_hmac_init(crypto_hmac_t *h, const void *key, size_t klen)
{
    uint8_t k[64] = {0}, pad[64];
    if (klen > 64) {
        sha256_t s;
        sha256_init(&s);
        sha256_update(&s, key, klen);
        sha256_final(&s, k);
    } else if (klen) {
        memcpy(k, key, klen);
    }
    for (int i = 0; i < 64; i++) {
        pad[i] = k[i] ^ 0x36;
    }
    sha256_init(&h->inner);
    sha256_update(&h->inner, pad, 64);
    for (int i = 0; i < 64; i++) {
        pad[i] = k[i] ^ 0x5c;
    }
    sha256_init(&h->outer);
    sha256_update(&h->outer, pad, 64);
    crypto_wipe(k, sizeof k);
    crypto_wipe(pad, sizeof pad);
}

void crypto_hmac_update(crypto_hmac_t *h, const void *data, size_t len)
{
    sha256_update(&h->inner, data, len);
}

void crypto_hmac_final(crypto_hmac_t *h, uint8_t out[32])
{
    uint8_t ih[32];
    sha256_final(&h->inner, ih);
    sha256_update(&h->outer, ih, 32);
    sha256_final(&h->outer, out);
    crypto_wipe(ih, sizeof ih);
}

void crypto_hmac_sha256(const void *key, size_t klen, const void *data, size_t len,
                        uint8_t out[32])
{
    crypto_hmac_t h;
    crypto_hmac_init(&h, key, klen);
    crypto_hmac_update(&h, data, len);
    crypto_hmac_final(&h, out);
    crypto_wipe(&h, sizeof h);
}

/* ---- PBKDF2 (RFC 8018 §5.2) ----------------------------------------------------------- */

void crypto_pbkdf2(const void *pw, size_t pwlen, const void *salt, size_t saltlen,
                   uint32_t iterations, uint8_t *out, size_t outlen)
{
    crypto_hmac_t key, h;
    uint8_t u[32], t[32];
    crypto_hmac_init(&key, pw, pwlen); /* the keyed state, copied for every HMAC */
    for (uint32_t block = 1; outlen > 0; block++) {
        uint8_t be[4] = {(uint8_t)(block >> 24), (uint8_t)(block >> 16), (uint8_t)(block >> 8),
                         (uint8_t)block};
        h = key;
        crypto_hmac_update(&h, salt, saltlen);
        crypto_hmac_update(&h, be, 4);
        crypto_hmac_final(&h, u);
        memcpy(t, u, 32);
        for (uint32_t i = 1; i < iterations; i++) {
            h = key;
            crypto_hmac_update(&h, u, 32);
            crypto_hmac_final(&h, u);
            for (int j = 0; j < 32; j++) {
                t[j] ^= u[j];
            }
        }
        size_t n = outlen < 32 ? outlen : 32;
        memcpy(out, t, n);
        out += n;
        outlen -= n;
    }
    crypto_wipe(&key, sizeof key);
    crypto_wipe(&h, sizeof h);
    crypto_wipe(u, sizeof u);
    crypto_wipe(t, sizeof t);
}

/* ---- AES-256 encryption (FIPS 197) ------------------------------------------------------ */

/* Not const: kept in SRAM, not in flash behind the XIP cache (timing). */
static uint8_t SBOX[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab,
    0x76, 0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4,
    0x72, 0xc0, 0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71,
    0xd8, 0x31, 0x15, 0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2,
    0xeb, 0x27, 0xb2, 0x75, 0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6,
    0xb3, 0x29, 0xe3, 0x2f, 0x84, 0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb,
    0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf, 0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45,
    0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8, 0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5,
    0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2, 0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44,
    0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73, 0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a,
    0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb, 0xe0, 0x32, 0x3a, 0x0a, 0x49,
    0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79, 0xe7, 0xc8, 0x37, 0x6d,
    0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08, 0xba, 0x78, 0x25,
    0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a, 0x70, 0x3e,
    0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e, 0xe1,
    0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb,
    0x16};

typedef struct {
    uint8_t rk[15][16]; /* the 15 round keys of AES-256 */
} aes256_t;

static void aes256_init(aes256_t *a, const uint8_t key[32])
{
    uint8_t *w = &a->rk[0][0];
    memcpy(w, key, 32);
    uint8_t rcon = 1;
    for (int i = 8; i < 60; i++) {
        uint8_t t[4];
        memcpy(t, w + (i - 1) * 4, 4);
        if (i % 8 == 0) {
            uint8_t x = t[0];
            t[0] = SBOX[t[1]] ^ rcon;
            t[1] = SBOX[t[2]];
            t[2] = SBOX[t[3]];
            t[3] = SBOX[x];
            rcon = (uint8_t)((rcon << 1) ^ ((rcon >> 7) * 0x1b));
        } else if (i % 8 == 4) {
            for (int j = 0; j < 4; j++) {
                t[j] = SBOX[t[j]];
            }
        }
        for (int j = 0; j < 4; j++) {
            w[i * 4 + j] = w[(i - 8) * 4 + j] ^ t[j];
        }
    }
}

static inline uint8_t xtime(uint8_t x)
{
    return (uint8_t)((x << 1) ^ ((x >> 7) * 0x1b));
}

static void aes256_block(const aes256_t *a, const uint8_t in[16], uint8_t out[16])
{
    uint8_t s[16];
    for (int i = 0; i < 16; i++) {
        s[i] = in[i] ^ a->rk[0][i];
    }
    for (int r = 1; r <= 14; r++) {
        uint8_t t[16];
        /* SubBytes and ShiftRows (the state is column by column) */
        for (int c = 0; c < 4; c++) {
            for (int row = 0; row < 4; row++) {
                t[c * 4 + row] = SBOX[s[((c + row) & 3) * 4 + row]];
            }
        }
        if (r < 14) { /* MixColumns */
            for (int c = 0; c < 4; c++) {
                uint8_t *col = t + c * 4;
                uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                uint8_t all = a0 ^ a1 ^ a2 ^ a3;
                col[0] = a0 ^ all ^ xtime(a0 ^ a1);
                col[1] = a1 ^ all ^ xtime(a1 ^ a2);
                col[2] = a2 ^ all ^ xtime(a2 ^ a3);
                col[3] = a3 ^ all ^ xtime(a3 ^ a0);
            }
        }
        for (int i = 0; i < 16; i++) {
            s[i] = t[i] ^ a->rk[r][i];
        }
    }
    memcpy(out, s, 16);
    crypto_wipe(s, sizeof s);
}

/* ---- GCM (SP 800-38D) ------------------------------------------------------------------- */

typedef struct {
    uint32_t h[4]; /* the hash key H, big-endian words */
    uint32_t y[4]; /* the running GHASH value */
} ghash_t;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* y = (y ^ block) * H in GF(2^128), bit by bit with masks (no secret-dependent branch). */
static void ghash_block(ghash_t *g, const uint8_t block[16])
{
    uint32_t x[4], z[4] = {0, 0, 0, 0}, v[4];
    for (int i = 0; i < 4; i++) {
        x[i] = g->y[i] ^ be32(block + 4 * i);
        v[i] = g->h[i];
    }
    for (int i = 0; i < 128; i++) {
        uint32_t bit = (x[i >> 5] >> (31 - (i & 31))) & 1;
        uint32_t m = 0u - bit;
        z[0] ^= v[0] & m;
        z[1] ^= v[1] & m;
        z[2] ^= v[2] & m;
        z[3] ^= v[3] & m;
        uint32_t lsb = 0u - (v[3] & 1);
        v[3] = (v[3] >> 1) | (v[2] << 31);
        v[2] = (v[2] >> 1) | (v[1] << 31);
        v[1] = (v[1] >> 1) | (v[0] << 31);
        v[0] = (v[0] >> 1) ^ (0xe1000000u & lsb);
    }
    memcpy(g->y, z, sizeof z);
}

static void ghash_data(ghash_t *g, const uint8_t *p, size_t len)
{
    while (len >= 16) {
        ghash_block(g, p);
        p += 16;
        len -= 16;
    }
    if (len) {
        uint8_t last[16] = {0};
        memcpy(last, p, len);
        ghash_block(g, last);
    }
}

static void gcm_setup(aes256_t *a, ghash_t *g, const uint8_t key[32])
{
    uint8_t h[16] = {0};
    aes256_init(a, key);
    aes256_block(a, h, h);
    for (int i = 0; i < 4; i++) {
        g->h[i] = be32(h + 4 * i);
        g->y[i] = 0;
    }
    crypto_wipe(h, sizeof h);
}

/* Counter mode from J0 + 1 */
static void gcm_ctr(const aes256_t *a, const uint8_t iv[12], const uint8_t *in, uint8_t *out,
                    size_t len)
{
    uint8_t ctr[16], ks[16];
    memcpy(ctr, iv, 12);
    uint32_t n = 2;
    while (len > 0) {
        put_be32(ctr + 12, n++);
        aes256_block(a, ctr, ks);
        size_t k = len < 16 ? len : 16;
        for (size_t i = 0; i < k; i++) {
            out[i] = in[i] ^ ks[i];
        }
        in += k;
        out += k;
        len -= k;
    }
    crypto_wipe(ks, sizeof ks);
}

static void gcm_tag(const aes256_t *a, ghash_t *g, const uint8_t iv[12], size_t aadlen,
                    size_t len, uint8_t tag[16])
{
    uint8_t lens[16], j0[16];
    uint64_t abits = (uint64_t)aadlen * 8, cbits = (uint64_t)len * 8;
    put_be32(lens, (uint32_t)(abits >> 32));
    put_be32(lens + 4, (uint32_t)abits);
    put_be32(lens + 8, (uint32_t)(cbits >> 32));
    put_be32(lens + 12, (uint32_t)cbits);
    ghash_block(g, lens);
    memcpy(j0, iv, 12);
    put_be32(j0 + 12, 1);
    aes256_block(a, j0, j0);
    for (int i = 0; i < 4; i++) {
        put_be32(tag + 4 * i, g->y[i] ^ be32(j0 + 4 * i));
    }
}

void crypto_gcm_seal(const uint8_t key[32], const uint8_t iv[12], const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out, uint8_t tag[16])
{
    aes256_t a;
    ghash_t g;
    gcm_setup(&a, &g, key);
    ghash_data(&g, aad, aadlen);
    gcm_ctr(&a, iv, in, out, len);
    ghash_data(&g, out, len);
    gcm_tag(&a, &g, iv, aadlen, len, tag);
    crypto_wipe(&a, sizeof a);
    crypto_wipe(&g, sizeof g);
}

bool crypto_gcm_open(const uint8_t key[32], const uint8_t iv[12], const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out,
                     const uint8_t tag[16])
{
    aes256_t a;
    ghash_t g;
    uint8_t want[16];
    gcm_setup(&a, &g, key);
    ghash_data(&g, aad, aadlen);
    ghash_data(&g, in, len); /* before decrypting: in and out may be one buffer */
    gcm_tag(&a, &g, iv, aadlen, len, want);
    bool ok = crypto_equal(want, tag, 16);
    if (ok) {
        gcm_ctr(&a, iv, in, out, len);
    } else if (len) {
        memset(out, 0, len);
    }
    crypto_wipe(&a, sizeof a);
    crypto_wipe(&g, sizeof g);
    crypto_wipe(want, sizeof want);
    return ok;
}

/* ---- Random bytes: HMAC-DRBG (SP 800-90A §10.1.2) -------------------------------------- */

static struct {
    uint8_t k[32], v[32];
    bool seeded;
} s_drbg;

static void drbg_update(const uint8_t *data, size_t len)
{
    for (uint8_t round = 0; round < (data ? 2 : 1); round++) {
        crypto_hmac_t h;
        crypto_hmac_init(&h, s_drbg.k, 32);
        crypto_hmac_update(&h, s_drbg.v, 32);
        crypto_hmac_update(&h, &round, 1);
        if (data) {
            crypto_hmac_update(&h, data, len);
        }
        crypto_hmac_final(&h, s_drbg.k);
        crypto_hmac_sha256(s_drbg.k, 32, s_drbg.v, 32, s_drbg.v);
        crypto_wipe(&h, sizeof h);
    }
}

static void drbg_reseed(void)
{
    uint32_t seed[16]; /* 512 bits from the hardware source each time */
    for (int i = 0; i < 16; i++) {
        seed[i] = hal_random();
    }
    if (!s_drbg.seeded) {
        memset(s_drbg.k, 0, 32);
        memset(s_drbg.v, 1, 32);
        s_drbg.seeded = true;
    }
    drbg_update((const uint8_t *)seed, sizeof seed);
    crypto_wipe(seed, sizeof seed);
}

void crypto_random(void *out, size_t len)
{
    uint8_t *p = out;
    drbg_reseed();
    while (len > 0) {
        crypto_hmac_sha256(s_drbg.k, 32, s_drbg.v, 32, s_drbg.v);
        size_t n = len < 32 ? len : 32;
        memcpy(p, s_drbg.v, n);
        p += n;
        len -= n;
    }
    drbg_update(NULL, 0);
}
