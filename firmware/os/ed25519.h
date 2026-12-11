/*
 * ed25519.h — checking Ed25519 signatures (RFC 8032, section 5.1.7), our own code: the app
 * store's signed catalogs (docs/store.md). Only checking: the device never signs.
 *
 * Not constant-time: everything it handles (keys, signatures, messages) is public.
 * Refuses an S that is not below the group order, a public key or R that is not a valid
 * point, and coordinates written in a non-canonical way. Uses the cofactorless check
 * ([S]B = R + [k]A, compared as encodings), like most libraries.
 */
#ifndef PDA_OS_ED25519_H
#define PDA_OS_ED25519_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool ed25519_verify(const uint8_t sig[64], const void *msg, size_t len, const uint8_t pub[32]);

/* For a big message read in parts: the caller hashes R || A || M with SHA-512 itself
 * (os/sha512.h) and passes the 64-byte digest. */
bool ed25519_verify_digest(const uint8_t sig[64], const uint8_t pub[32], const uint8_t digest[64]);

#endif
