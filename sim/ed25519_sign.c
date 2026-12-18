/*
 * ed25519_sign.c — Ed25519 signing for the simulator only (simlib_sign, sim/simlib.h), so a
 * host can make a signed app list for the device's Store to show (Almanac Studio's Store page
 * preview). Never in the firmware: the device only checks signatures (os/ed25519.c).
 *
 * The curve code is os/ed25519.c's, compiled again here under other names. Its base-point
 * multiplication is not constant-time, which is fine for the throwaway keys of a preview and
 * a reason this stays out of anything that signs for real (RFC 8032 5.1.6).
 */
#define ed25519_verify        sim_sign_unused_verify
#define ed25519_verify_digest sim_sign_unused_verify_digest
#include "../firmware/os/ed25519.c"
#undef ed25519_verify
#undef ed25519_verify_digest

#include "simlib.h"

/* [k]B, k below L, encoded. */
static void base_mult(uint8_t out[32], const uint8_t k[32])
{
    setup();
    int8_t d[256];
    int n = signed_digits(d, k);
    ge acc;
    fe_set(acc.x, 0);
    fe_set(acc.y, 1);
    fe_set(acc.z, 1);
    fe_set(acc.t, 0);
    for (int i = n - 1; i >= 0; i--) {
        ge_double(&acc, &acc, d[i] != 0);
        if (d[i]) {
            add_digit(&acc, s_b, d[i]);
        }
    }
    ge_encode(out, &acc);
}

/* The secret scalar (reduced mod L) and the prefix, from the 32-byte seed (RFC 8032 5.1.5). */
static void expand(const uint8_t seed[32], uint8_t a[32], uint8_t prefix[32])
{
    uint8_t h[64], wide[64] = {0};
    sha512_t s;
    sha512_init(&s);
    sha512_update(&s, seed, 32);
    sha512_final(&s, h);
    h[0] &= 248;
    h[31] &= 127;
    h[31] |= 64;
    memcpy(wide, h, 32);
    reduce(a, wide); /* [a]B is [a mod L]B: B's order is L */
    memcpy(prefix, h + 32, 32);
}

void simlib_sign_key(const uint8_t seed[32], uint8_t pub[32])
{
    uint8_t a[32], prefix[32];
    expand(seed, a, prefix);
    base_mult(pub, a);
}

void simlib_sign(const uint8_t seed[32], const void *msg, size_t len, uint8_t sig[64])
{
    uint8_t a[32], prefix[32], pub[32], h[64], r[32], k[32];
    expand(seed, a, prefix);
    base_mult(pub, a);
    sha512_t s;
    sha512_init(&s); /* r = H(prefix || M) mod L, R = [r]B */
    sha512_update(&s, prefix, 32);
    sha512_update(&s, msg, len);
    sha512_final(&s, h);
    reduce(r, h);
    base_mult(sig, r);
    sha512_init(&s); /* k = H(R || A || M) mod L */
    sha512_update(&s, sig, 32);
    sha512_update(&s, pub, 32);
    sha512_update(&s, msg, len);
    sha512_final(&s, h);
    reduce(k, h);
    /* S = (r + k a) mod L: the product in 64 bytes, r added, reduced */
    uint32_t acc[64] = {0};
    for (int i = 0; i < 32; i++) {
        for (int j = 0; j < 32; j++) {
            acc[i + j] += (uint32_t)k[i] * a[j];
        }
    }
    for (int i = 0; i < 32; i++) {
        acc[i] += r[i];
    }
    uint8_t wide[64];
    uint32_t carry = 0;
    for (int i = 0; i < 64; i++) {
        uint32_t v = acc[i] + carry;
        wide[i] = (uint8_t)v;
        carry = v >> 8;
    }
    reduce(sig + 32, wide);
}
