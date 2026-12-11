/*
 * ed25519.c — checking Ed25519 signatures (see ed25519.h), written from RFC 8032.
 *
 * Field elements mod p = 2^255 - 19 are 16 signed 64-bit limbs of 16 bits each (radix
 * 2^16), so products never overflow: reduction folds the top half down times 38
 * (2^256 = 38 mod p). Points use extended coordinates (X:Y:Z:T), x = X/Z, y = Y/Z,
 * xy = T/Z, with the a = -1 twisted Edwards addition law, which also doubles.
 * The curve constants are computed once from their definitions, not typed in.
 */
#include "os/ed25519.h"

#include <string.h>

#include "os/sha512.h"

typedef int64_t fe[16];

typedef struct {
    fe x, y, z, t;
} ge;

static void fe_set(fe o, int64_t v)
{
    memset(o, 0, sizeof(fe));
    o[0] = v;
}

static void fe_copy(fe o, const fe a)
{
    memcpy(o, a, sizeof(fe));
}

/* Moves each limb's overflow into the next; the top limb's wraps to the bottom x 38. */
static void fe_carry(fe o)
{
    for (int i = 0; i < 16; i++) {
        int64_t c = o[i] >> 16; /* arithmetic shift: floor, also for negatives */
        o[i] -= c * 65536;
        if (i < 15) {
            o[i + 1] += c;
        } else {
            o[0] += 38 * c;
        }
    }
}

static void fe_add(fe o, const fe a, const fe b)
{
    for (int i = 0; i < 16; i++) {
        o[i] = a[i] + b[i];
    }
}

static void fe_sub(fe o, const fe a, const fe b)
{
    for (int i = 0; i < 16; i++) {
        o[i] = a[i] - b[i];
    }
}

static void fe_mul(fe o, const fe a, const fe b)
{
    int64_t t[31] = {0};
    for (int i = 0; i < 16; i++) {
        for (int j = 0; j < 16; j++) {
            t[i + j] += a[i] * b[j];
        }
    }
    for (int i = 0; i < 15; i++) {
        t[i] += 38 * t[i + 16];
    }
    for (int i = 0; i < 16; i++) {
        o[i] = t[i];
    }
    fe_carry(o);
    fe_carry(o);
}

static void fe_sq(fe o, const fe a)
{
    fe_mul(o, a, a);
}

/* The canonical 32 bytes (fully reduced). */
static void fe_pack(uint8_t out[32], const fe a)
{
    fe t, m;
    fe_copy(t, a);
    fe_carry(t);
    fe_carry(t);
    fe_carry(t);
    for (int pass = 0; pass < 2; pass++) { /* subtract p while the result stays >= 0 */
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        m[14] &= 0xffff;
        bool borrow = (m[15] >> 16) & 1;
        if (!borrow) {
            fe_copy(t, m);
        }
    }
    for (int i = 0; i < 16; i++) {
        out[2 * i] = (uint8_t)(t[i] & 0xff);
        out[2 * i + 1] = (uint8_t)((t[i] >> 8) & 0xff);
    }
}

static void fe_unpack(fe o, const uint8_t in[32])
{
    for (int i = 0; i < 16; i++) {
        o[i] = in[2 * i] | ((int64_t)in[2 * i + 1] << 8);
    }
    o[15] &= 0x7fff;
}

static bool fe_equal(const fe a, const fe b)
{
    uint8_t x[32], y[32];
    fe_pack(x, a);
    fe_pack(y, b);
    return memcmp(x, y, 32) == 0;
}

static bool fe_is_zero(const fe a)
{
    static const uint8_t zero[32];
    uint8_t x[32];
    fe_pack(x, a);
    return memcmp(x, zero, 32) == 0;
}

static int fe_parity(const fe a)
{
    uint8_t x[32];
    fe_pack(x, a);
    return x[0] & 1;
}

/* a ^ e, e as 32 little-endian bytes (public exponents only). */
static void fe_pow(fe o, const fe a, const uint8_t e[32])
{
    fe r, base;
    fe_set(r, 1);
    fe_copy(base, a);
    for (int bit = 255; bit >= 0; bit--) {
        fe_sq(r, r);
        if ((e[bit >> 3] >> (bit & 7)) & 1) {
            fe_mul(r, r, base);
        }
    }
    fe_copy(o, r);
}

/* Exponents: p - 2 (inverse), (p - 5) / 8 (square roots), (p - 1) / 4 (sqrt(-1)). */
static void exponent(uint8_t e[32], uint8_t low, uint8_t high)
{
    memset(e, 0xff, 32);
    e[0] = low;
    e[31] = high;
}

static void fe_inv(fe o, const fe a)
{
    uint8_t e[32];
    exponent(e, 0xeb, 0x7f); /* 2^255 - 21 */
    fe_pow(o, a, e);
}

static fe D, D2, SQRTM1;
static ge B;
static bool s_ready;

/* RFC 8032 5.1.3: a point from 32 bytes; false if they are not one (or not canonical). */
static bool ge_decode(ge *p, const uint8_t s[32])
{
    fe y, u, v, v3, x, t, one;
    fe_unpack(y, s);
    uint8_t canon[32];
    fe_pack(canon, y);
    canon[31] |= s[31] & 0x80;
    if (memcmp(canon, s, 32) != 0) {
        return false; /* y >= p */
    }
    int sign = s[31] >> 7;
    fe_set(one, 1);
    fe_sq(u, y);
    fe_mul(v, u, D);
    fe_sub(u, u, one); /* u = y^2 - 1 */
    fe_add(v, v, one); /* v = d y^2 + 1 */
    fe_sq(v3, v);
    fe_mul(v3, v3, v); /* v^3 */
    fe_sq(t, v3);
    fe_mul(t, t, v);
    fe_mul(t, t, u); /* u v^7 */
    uint8_t e[32];
    exponent(e, 0xfd, 0x0f); /* (p - 5) / 8 = 2^252 - 3 */
    fe_pow(t, t, e);
    fe_mul(x, t, v3);
    fe_mul(x, x, u); /* x = u v^3 (u v^7)^((p-5)/8) */
    fe_sq(t, x);
    fe_mul(t, t, v); /* v x^2 */
    if (!fe_equal(t, u)) {
        fe zero, nu;
        fe_set(zero, 0);
        fe_sub(nu, zero, u);
        if (!fe_equal(t, nu)) {
            return false;
        }
        fe_mul(x, x, SQRTM1);
    }
    if (fe_is_zero(x) && sign) {
        return false;
    }
    if (fe_parity(x) != sign) {
        fe zero;
        fe_set(zero, 0);
        fe_sub(x, zero, x);
    }
    fe_copy(p->x, x);
    fe_copy(p->y, y);
    fe_set(p->z, 1);
    fe_mul(p->t, x, y);
    return true;
}

static void ge_encode(uint8_t s[32], const ge *p)
{
    fe zi, x, y;
    fe_inv(zi, p->z);
    fe_mul(x, p->x, zi);
    fe_mul(y, p->y, zi);
    fe_pack(s, y);
    s[31] ^= (uint8_t)(fe_parity(x) << 7);
}

/* r = p + q (add-2008-hwcd-3); r may be p or q. */
static void ge_add(ge *r, const ge *p, const ge *q)
{
    fe a, b, c, d, e, f, g, h, t;
    fe_sub(a, p->y, p->x);
    fe_sub(t, q->y, q->x);
    fe_mul(a, a, t);
    fe_add(b, p->y, p->x);
    fe_add(t, q->y, q->x);
    fe_mul(b, b, t);
    fe_mul(c, p->t, q->t);
    fe_mul(c, c, D2);
    fe_mul(d, p->z, q->z);
    fe_add(d, d, d);
    fe_sub(e, b, a);
    fe_sub(f, d, c);
    fe_add(g, d, c);
    fe_add(h, b, a);
    fe_mul(r->x, e, f);
    fe_mul(r->y, g, h);
    fe_mul(r->t, e, h);
    fe_mul(r->z, f, g);
}

/* r = [k]p, k 32 little-endian bytes (public). */
static void ge_mul(ge *r, const ge *p, const uint8_t k[32])
{
    ge acc;
    fe_set(acc.x, 0);
    fe_set(acc.y, 1);
    fe_set(acc.z, 1);
    fe_set(acc.t, 0);
    for (int bit = 255; bit >= 0; bit--) {
        ge_add(&acc, &acc, &acc);
        if ((k[bit >> 3] >> (bit & 7)) & 1) {
            ge_add(&acc, &acc, p);
        }
    }
    *r = acc;
}

static void setup(void)
{
    if (s_ready) {
        return;
    }
    fe n, m, zero;
    fe_set(zero, 0);
    fe_set(n, 121665);
    fe_sub(n, zero, n);
    fe_set(m, 121666);
    fe_inv(m, m);
    fe_mul(D, n, m); /* d = -121665 / 121666 */
    fe_add(D2, D, D);
    fe two;
    fe_set(two, 2);
    uint8_t e[32];
    exponent(e, 0xfb, 0x1f); /* (p - 1) / 4 = 2^253 - 5 */
    fe_pow(SQRTM1, two, e); /* 2 is not a square mod p, so this is a square root of -1 */
    fe four, five, y;
    fe_set(four, 4);
    fe_set(five, 5);
    fe_inv(five, five);
    fe_mul(y, four, five); /* the base point: y = 4/5, x even */
    uint8_t enc[32];
    fe_pack(enc, y);
    ge_decode(&B, enc);
    s_ready = true;
}

/* The group order L = 2^252 + 27742317777372353535851937790883648493, little-endian. */
static const uint8_t L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                              0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
                              0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};

/* a < b, both 32 little-endian bytes. */
static bool below(const uint8_t a[32], const uint8_t b[32])
{
    for (int i = 31; i >= 0; i--) {
        if (a[i] != b[i]) {
            return a[i] < b[i];
        }
    }
    return false;
}

/* out = h mod L, h 64 little-endian bytes: a bit at a time (it is done once a check). */
static void reduce(uint8_t out[32], const uint8_t h[64])
{
    uint8_t r[33] = {0};
    for (int bit = 511; bit >= 0; bit--) {
        int c = (h[bit >> 3] >> (bit & 7)) & 1;
        for (int i = 0; i < 33; i++) { /* r = 2r + c */
            int v = (r[i] << 1) | c;
            r[i] = (uint8_t)v;
            c = v >> 8;
        }
        if (r[32] || !below(r, L)) { /* r -= L */
            int borrow = 0;
            for (int i = 0; i < 33; i++) {
                int v = r[i] - (i < 32 ? L[i] : 0) - borrow;
                borrow = v < 0;
                r[i] = (uint8_t)(v + (borrow ? 256 : 0));
            }
        }
    }
    memcpy(out, r, 32);
}

bool ed25519_verify_digest(const uint8_t sig[64], const uint8_t pub[32], const uint8_t digest[64])
{
    setup();
    if (!below(sig + 32, L)) {
        return false; /* S must be below L (RFC 8032 5.1.7, step 1) */
    }
    ge a, r;
    if (!ge_decode(&a, pub) || !ge_decode(&r, sig)) {
        return false;
    }
    uint8_t k[32];
    reduce(k, digest);
    /* [S]B - [k]A must equal R */
    ge sb, ka;
    ge_mul(&sb, &B, sig + 32);
    fe zero;
    fe_set(zero, 0);
    fe_sub(a.x, zero, a.x);
    fe_sub(a.t, zero, a.t);
    ge_mul(&ka, &a, k);
    ge_add(&sb, &sb, &ka);
    uint8_t check[32];
    ge_encode(check, &sb);
    return memcmp(check, sig, 32) == 0;
}

bool ed25519_verify(const uint8_t sig[64], const void *msg, size_t len, const uint8_t pub[32])
{
    sha512_t s;
    uint8_t h[64];
    sha512_init(&s);
    sha512_update(&s, sig, 32);
    sha512_update(&s, pub, 32);
    sha512_update(&s, msg, len);
    sha512_final(&s, h);
    return ed25519_verify_digest(sig, pub, h);
}
