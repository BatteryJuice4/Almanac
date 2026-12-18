/*
 * x25519.c — X25519 (x25519.h), written from RFC 7748 section 5: the Montgomery ladder on
 * u coordinates, with a constant-time swap, on os/fe25519.h's arithmetic.
 */
#include "os/x25519.h"

#include "os/fe25519.h"

/* Swaps a and b when bit is 1, without a branch. */
static void fe_cswap(fe a, fe b, int32_t bit)
{
    int32_t mask = -bit;
    for (int i = 0; i < 10; i++) {
        int32_t t = mask & (a[i] ^ b[i]);
        a[i] ^= t;
        b[i] ^= t;
    }
}

bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32])
{
    uint8_t k[32];
    memcpy(k, scalar, 32);
    k[0] &= 248;
    k[31] &= 127;
    k[31] |= 64;
    fe x1, x2, z2, x3, z3, a, aa, b, bb, e, c, d, da, cb, t, a24;
    fe_unpack(x1, point); /* the top bit is left out, as the RFC says */
    fe_set(x2, 1);
    fe_set(z2, 0);
    fe_copy(x3, x1);
    fe_set(z3, 1);
    fe_set(a24, 121665);
    int32_t swap = 0;
    for (int i = 254; i >= 0; i--) {
        int32_t bit = (k[i >> 3] >> (i & 7)) & 1;
        swap ^= bit;
        fe_cswap(x2, x3, swap);
        fe_cswap(z2, z3, swap);
        swap = bit;
        fe_add(a, x2, z2);
        fe_sq(aa, a);
        fe_sub(b, x2, z2);
        fe_sq(bb, b);
        fe_sub(e, aa, bb);
        fe_add(c, x3, z3);
        fe_sub(d, x3, z3);
        fe_mul(da, d, a);
        fe_mul(cb, c, b);
        fe_add(t, da, cb);
        fe_sq(x3, t);
        fe_sub(t, da, cb);
        fe_sq(t, t);
        fe_mul(z3, x1, t);
        fe_mul(x2, aa, bb);
        fe_mul(t, a24, e);
        fe_add(t, aa, t);
        fe_mul(z2, e, t);
    }
    fe_cswap(x2, x3, swap);
    fe_cswap(z2, z3, swap);
    fe_inv(z2, z2);
    fe_mul(x2, x2, z2);
    fe_pack(out, x2);
    memset(k, 0, sizeof(k));
    uint8_t any = 0;
    for (int i = 0; i < 32; i++) {
        any |= out[i];
    }
    return any != 0;
}

void x25519_public(uint8_t pub[32], const uint8_t secret[32])
{
    static const uint8_t nine[32] = {9};
    x25519(pub, secret, nine);
}
