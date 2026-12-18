/*
 * ed25519.c — checking Ed25519 signatures (see ed25519.h), written from RFC 8032.
 *
 * The field arithmetic is os/fe25519.h's (shared with X25519).
 * Points use extended coordinates (X:Y:Z:T), x = X/Z, y = Y/Z, xy = T/Z, with the a = -1
 * twisted Edwards addition law. [S]B - [k]A is worked out in one pass of doublings, adding
 * odd multiples of both points (width-5 signed digits), since nothing here is secret.
 * The curve constants are computed once from their definitions, not typed in.
 */
#include "os/ed25519.h"

#include <string.h>

#include "os/sha512.h"

#include "os/fe25519.h"

typedef struct {
    fe x, y, z, t;
} ge;

static fe D, D2, SQRTM1;
#define ODD_N 8 /* P, 3P, 5P .. 15P */
static ge s_b[ODD_N]; /* the base point's */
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
    fe_pow_root(t, t);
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

/* r = 2p (dbl-2008-hwcd); r may be p. T is left out when only doubling follows. */
static void ge_double(ge *r, const ge *p, bool want_t)
{
    fe a, b, c, e, f, g, h;
    fe_sq(a, p->x);
    fe_sq(b, p->y);
    fe_sqn(c, p->z, 1);
    fe_add(e, p->x, p->y);
    fe_sq(e, e);
    fe_add(h, a, b); /* -H */
    fe_sub(e, e, h); /* 2XY */
    fe_sub(g, b, a);
    /* F = G - C has four tight parts: one too many for a product (the top of this file). */
    int64_t t[10];
    for (int i = 0; i < 10; i++) {
        t[i] = (int64_t)c[i] - g[i]; /* -F */
    }
    fe_carry(f, t);
    /* With F and H negated, all of X, Y, Z and T come out negated: the same point. */
    fe_mul(r->x, e, f);
    fe_mul(r->y, g, h);
    fe_mul(r->z, f, g);
    if (want_t) {
        fe_mul(r->t, e, h);
    }
}

static void ge_neg(ge *p)
{
    fe zero;
    fe_set(zero, 0);
    fe_sub(p->x, zero, p->x);
    fe_sub(p->t, zero, p->t);
}

static void odd_multiples(ge o[ODD_N], const ge *p)
{
    ge two;
    ge_double(&two, p, true);
    o[0] = *p;
    for (int i = 1; i < ODD_N; i++) {
        ge_add(&o[i], &o[i - 1], &two);
    }
}

/* k (32 little-endian bytes, below 2^253) as digits, one a bit, 0 or odd and within
 * -15 .. 15, with at least four zeros after each that is not 0. Returns how many. */
static int signed_digits(int8_t d[256], const uint8_t k[32])
{
    int n = 0, carry = 0;
    memset(d, 0, 256);
    for (int i = 0; i < 256;) {
        int bit = (k[i >> 3] >> (i & 7)) & 1;
        if (bit == carry) { /* 0, or 1 + 1: the digit is 0 and the carry goes on */
            i++;
            continue;
        }
        int v = 0;
        for (int j = 0; j < 5 && i + j < 256; j++) {
            v |= ((k[(i + j) >> 3] >> ((i + j) & 7)) & 1) << j;
        }
        v += carry;
        carry = v >> 4; /* 16 or more: as -16 .. -1 and one more above */
        d[i] = (int8_t)(v - (carry << 5));
        n = i + 1;
        i += 5;
    }
    return n;
}

static void add_digit(ge *acc, const ge odd[ODD_N], int d)
{
    ge p = odd[(d < 0 ? -d : d) / 2];
    if (d < 0) {
        ge_neg(&p);
    }
    ge_add(acc, acc, &p);
}

static void setup(void)
{
    if (s_ready) {
        return;
    }
    fe n, m, two;
    fe_set(n, -121665);
    fe_set(m, 121666);
    fe_inv(m, m);
    fe_mul(D, n, m); /* d = -121665 / 121666 */
    int64_t d2[10];
    for (int i = 0; i < 10; i++) {
        d2[i] = 2 * (int64_t)D[i];
    }
    fe_carry(D2, d2);
    /* 2 is not a square mod p, so 2^((p - 1) / 4) is a square root of -1; (p - 1) / 4 =
     * 2 (p - 5) / 8 + 1. */
    fe_set(two, 2);
    fe_pow_root(SQRTM1, two);
    fe_sq(SQRTM1, SQRTM1);
    fe_mul(SQRTM1, SQRTM1, two);
    fe four, five, y;
    fe_set(four, 4);
    fe_set(five, 5);
    fe_inv(five, five);
    fe_mul(y, four, five); /* the base point: y = 4/5, x even */
    uint8_t enc[32];
    fe_pack(enc, y);
    ge b;
    ge_decode(&b, enc);
    odd_multiples(s_b, &b);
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
    ge a, acc, odd[ODD_N];
    if (!ge_decode(&a, pub)) {
        return false;
    }
    uint8_t k[32];
    reduce(k, digest);
    /* [S]B - [k]A must equal R. Its one encoding is compared, so an R that is not a point,
     * or not in its one right form, never matches. */
    ge_neg(&a);
    odd_multiples(odd, &a);
    int8_t ds[256], dk[256];
    int ns = signed_digits(ds, sig + 32), nk = signed_digits(dk, k);
    fe_set(acc.x, 0);
    fe_set(acc.y, 1);
    fe_set(acc.z, 1);
    fe_set(acc.t, 0);
    for (int i = (ns > nk ? ns : nk) - 1; i >= 0; i--) {
        ge_double(&acc, &acc, ds[i] || dk[i]);
        if (ds[i]) {
            add_digit(&acc, s_b, ds[i]);
        }
        if (dk[i]) {
            add_digit(&acc, odd, dk[i]);
        }
    }
    uint8_t check[32];
    ge_encode(check, &acc);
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
