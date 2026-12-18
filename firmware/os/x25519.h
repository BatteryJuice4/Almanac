/*
 * x25519.h — the X25519 key exchange (RFC 7748), for pairing with Almanac Desktop over Wi-Fi
 * (os/linksec.c). Our own code on os/fe25519.h; constant time.
 */
#ifndef PDA_OS_X25519_H
#define PDA_OS_X25519_H

#include <stdbool.h>
#include <stdint.h>

/* out = scalar * point (u coordinates, 32 bytes little-endian; the scalar is clamped).
 * False when the result is all zeros (a point of small order: the other side cheated). */
bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
/* The public key for a secret: scalar * 9. */
void x25519_public(uint8_t pub[32], const uint8_t secret[32]);

#endif
