/*
 * fe25519.h — arithmetic mod p = 2^255 - 19 for Ed25519 (ed25519.c) and X25519 (x25519.c),
 * written from RFC 8032 and RFC 7748. Included by both: the functions are static, so each
 * file gets the ones it uses, inlined where the compiler likes.
 *
 * Made for 32-bit processors with a 32 x 32 -> 64 bit multiply: field elements are 10 signed
 * limbs of 26 and 25 bits in turn (limb i stands for 2^ceil(25.5 i)), so a product takes 100
 * multiplies and needs no carries in between. Products leave limbs "tight": |even| <= 2^25 + a
 * little, |odd| <= 2^24 + a little. A product's factors may be sums and differences of up to
 * three tight elements. Nothing here branches on the values, so it suits secrets (X25519).
 */
#ifndef PDA_OS_FE25519_H
#define PDA_OS_FE25519_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define FE_UNUSED __attribute__((unused))

typedef int32_t fe[10];

#define BITS(i) (26 - ((i) & 1)) /* of limb i */

FE_UNUSED static void fe_set(fe o, int32_t v)
{
    memset(o, 0, sizeof(fe));
    o[0] = v;
}

FE_UNUSED static void fe_copy(fe o, const fe a)
{
    memcpy(o, a, sizeof(fe));
}

FE_UNUSED static void fe_add(fe o, const fe a, const fe b)
{
    for (int i = 0; i < 10; i++) {
        o[i] = a[i] + b[i];
    }
}

FE_UNUSED static void fe_sub(fe o, const fe a, const fe b)
{
    for (int i = 0; i < 10; i++) {
        o[i] = a[i] - b[i];
    }
}

/* Tight limbs from 64-bit sums: each limb's overflow (rounded, so what stays is in the
 * middle of its range) goes to the next, the top one's back to the bottom times 19. */
FE_UNUSED static void fe_carry(fe o, int64_t t[10])
{
    for (int i = 0; i < 10; i++) {
        int64_t c = (t[i] + ((int64_t)1 << (BITS(i) - 1))) >> BITS(i);
        t[i] -= c * ((int64_t)1 << BITS(i));
        if (i < 9) {
            t[i + 1] += c;
        } else {
            t[0] += 19 * c;
        }
    }
    int64_t c = (t[0] + (1 << 25)) >> 26;
    t[0] -= c * (1 << 26);
    t[1] += c;
    for (int i = 0; i < 10; i++) {
        o[i] = (int32_t)t[i];
    }
}

/* Two odd limbs' product stands for twice the limb it lands on; past the top, 19 times. */
FE_UNUSED static void fe_mul(fe o, const fe a, const fe b)
{
    int32_t b19[10], a2[10];
    int64_t t[10];
    for (int i = 0; i < 10; i++) {
        b19[i] = 19 * b[i];
        a2[i] = (i & 1) ? 2 * a[i] : a[i];
    }
    for (int k = 0; k < 10; k++) {
        const int32_t *ai = (k & 1) ? a : a2; /* k even: i and k - i are odd together */
        int64_t s = 0;
        for (int i = 0; i <= k; i++) {
            s += (int64_t)ai[i] * b[k - i];
        }
        for (int i = k + 1; i < 10; i++) {
            s += (int64_t)ai[i] * b19[10 + k - i];
        }
        t[k] = s;
    }
    fe_carry(o, t);
}

/* a^2, or 2 a^2: each pair of different limbs is multiplied once. */
FE_UNUSED static void fe_sqn(fe o, const fe a, int twice)
{
    int32_t a19[10];
    int64_t t[10];
    for (int i = 0; i < 10; i++) {
        a19[i] = 19 * a[i];
    }
    for (int k = 0; k < 10; k++) {
        int64_t s = 0;
        for (int i = 0; 2 * i < k; i++) {
            s += (int64_t)a[i] * a[k - i];
        }
        for (int i = k + 1; 2 * i < 10 + k; i++) {
            s += (int64_t)a[i] * a19[10 + k - i];
        }
        s *= 2;
        if (!(k & 1)) {
            /* the squares, and the odd-odd products' extra factor of 2 */
            for (int i = 1; 2 * i < k; i += 2) {
                s += 2 * ((int64_t)a[i] * a[k - i]);
            }
            for (int i = (k + 1) | 1; 2 * i < 10 + k; i += 2) {
                s += 2 * ((int64_t)a[i] * a19[10 + k - i]);
            }
            int h = k / 2, g = 5 + h;
            s += ((int64_t)a[h] * a[h]) << (h & 1);
            s += ((int64_t)a[g] * a19[g]) * (1 + (g & 1));
        }
        t[k] = twice ? 2 * s : s;
    }
    fe_carry(o, t);
}

FE_UNUSED static void fe_sq(fe o, const fe a)
{
    fe_sqn(o, a, 0);
}

/* The canonical 32 bytes (fully reduced). */
FE_UNUSED static void fe_pack(uint8_t out[32], const fe a)
{
    int64_t t[10];
    fe h;
    for (int i = 0; i < 10; i++) {
        t[i] = a[i];
    }
    fe_carry(h, t);
    /* q = floor(h / p): h + 19 q, with the bits from 2^255 up dropped, is h mod p. */
    int32_t q = (19 * h[9] + (1 << 24)) >> 25;
    for (int i = 0; i < 10; i++) {
        q = (h[i] + q) >> BITS(i);
    }
    h[0] += 19 * q;
    for (int i = 0; i < 10; i++) {
        int32_t c = h[i] >> BITS(i);
        h[i] -= c * (1 << BITS(i));
        if (i < 9) {
            h[i + 1] += c;
        }
    }
    uint64_t acc = 0;
    int bits = 0, n = 0;
    for (int i = 0; i < 10; i++) {
        acc |= (uint64_t)(uint32_t)h[i] << bits;
        bits += BITS(i);
        while (bits >= 8 || (i == 9 && bits > 0)) {
            out[n++] = (uint8_t)acc;
            acc >>= 8;
            bits -= 8;
        }
    }
}

FE_UNUSED static void fe_unpack(fe o, const uint8_t in[32])
{
    uint64_t acc = 0;
    int bits = 0, n = 0;
    int64_t t[10];
    for (int i = 0; i < 10; i++) {
        while (bits < BITS(i)) {
            acc |= (uint64_t)in[n++] << bits;
            bits += 8;
        }
        t[i] = (int64_t)(acc & ((1u << BITS(i)) - 1)); /* limb 9 leaves the top bit out */
        acc >>= BITS(i);
        bits -= BITS(i);
    }
    fe_carry(o, t);
}

FE_UNUSED static bool fe_equal(const fe a, const fe b)
{
    uint8_t x[32], y[32];
    fe_pack(x, a);
    fe_pack(y, b);
    return memcmp(x, y, 32) == 0;
}

FE_UNUSED static bool fe_is_zero(const fe a)
{
    static const uint8_t zero[32];
    uint8_t x[32];
    fe_pack(x, a);
    return memcmp(x, zero, 32) == 0;
}

FE_UNUSED static int fe_parity(const fe a)
{
    uint8_t x[32];
    fe_pack(x, a);
    return x[0] & 1;
}

/* a^(2^n) */
FE_UNUSED static void fe_sqs(fe o, const fe a, int n)
{
    fe_copy(o, a);
    while (n-- > 0) {
        fe_sq(o, o);
    }
}

/* o = a^(2^250 - 1), and a11 = a^11: what the powers below have in common. x_n stands for
 * a^(2^n - 1), and x_(m+n) = x_m^(2^n) x_n. */
FE_UNUSED static void fe_pow250(fe o, fe a11, const fe a)
{
    fe a2, a9, x5, x10, x20, x50, x100, t;
    fe_sq(a2, a);
    fe_sqs(t, a2, 2);
    fe_mul(a9, t, a);
    fe_mul(a11, a9, a2);
    fe_sq(t, a11); /* a^22 */
    fe_mul(x5, t, a9);
    fe_sqs(t, x5, 5);
    fe_mul(x10, t, x5);
    fe_sqs(t, x10, 10);
    fe_mul(x20, t, x10);
    fe_sqs(t, x20, 20);
    fe_mul(t, t, x20); /* x40 */
    fe_sqs(t, t, 10);
    fe_mul(x50, t, x10);
    fe_sqs(t, x50, 50);
    fe_mul(x100, t, x50);
    fe_sqs(t, x100, 100);
    fe_mul(t, t, x100); /* x200 */
    fe_sqs(t, t, 50);
    fe_mul(o, t, x50);
}

/* a^(p - 2) = a^(2^255 - 21) = 1/a */
FE_UNUSED static void fe_inv(fe o, const fe a)
{
    fe t, a11;
    fe_pow250(t, a11, a);
    fe_sqs(t, t, 5);
    fe_mul(o, t, a11);
}

/* a^((p - 5) / 8) = a^(2^252 - 3), for square roots */
FE_UNUSED static void fe_pow_root(fe o, const fe a)
{
    fe t, a11;
    fe_pow250(t, a11, a);
    fe_sqs(t, t, 2);
    fe_mul(o, t, a);
}

#endif
