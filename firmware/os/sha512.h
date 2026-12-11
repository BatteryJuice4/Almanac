/* sha512.h — SHA-512 (FIPS 180-4), our own code: Ed25519 signatures need it (os/ed25519.c). */
#ifndef PDA_OS_SHA512_H
#define PDA_OS_SHA512_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t h[8];
    uint64_t bytes; /* message length so far (messages under 2^64 bytes) */
    uint8_t buf[128];
    int n;
} sha512_t;

void sha512_init(sha512_t *s);
void sha512_update(sha512_t *s, const void *data, size_t len);
void sha512_final(sha512_t *s, uint8_t out[64]);
void sha512(const void *data, size_t len, uint8_t out[64]);

#endif
