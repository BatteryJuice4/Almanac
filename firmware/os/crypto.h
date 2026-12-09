/* crypto.h — cryptography for apps (pda.h revision 21) and the OS: HMAC-SHA-256,
 * PBKDF2-HMAC-SHA-256 (RFC 8018), AES-256-GCM (NIST SP 800-38D, 96-bit IVs) and random
 * bytes from an HMAC-DRBG (SP 800-90A, SHA-256) reseeded from hal_random() on every call.
 *
 * Our own portable code, the same on the device, in the simulator and wherever the
 * simulator is a library (Studio, the Rust SDK), so data sealed in one opens in the
 * others; checked against independent implementations by tests/unit/test_crypto.c.
 * Constant-time where it matters on this chip: the GHASH multiply and the tag check have
 * no secret-dependent branches; AES uses a table S-box, kept in SRAM (the RP2350 has
 * no data cache there; flash is behind the XIP cache). crypto_random is for the app's
 * task (core 0). */
#ifndef PDA_OS_CRYPTO_H
#define PDA_OS_CRYPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sha256.h"

typedef struct {
    sha256_t inner, outer;
} crypto_hmac_t;

void crypto_hmac_init(crypto_hmac_t *h, const void *key, size_t klen);
void crypto_hmac_update(crypto_hmac_t *h, const void *data, size_t len);
void crypto_hmac_final(crypto_hmac_t *h, uint8_t out[32]);
void crypto_hmac_sha256(const void *key, size_t klen, const void *data, size_t len,
                        uint8_t out[32]);

/* PBKDF2-HMAC-SHA-256: out (any length) from the password, salt and iteration count. */
void crypto_pbkdf2(const void *pw, size_t pwlen, const void *salt, size_t saltlen,
                   uint32_t iterations, uint8_t *out, size_t outlen);

/* AES-256-GCM with a 12-byte IV and a 16-byte tag. in and out may be the same buffer.
 * open returns false (and clears out) when the tag does not match. */
void crypto_gcm_seal(const uint8_t key[32], const uint8_t iv[12], const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out, uint8_t tag[16]);
bool crypto_gcm_open(const uint8_t key[32], const uint8_t iv[12], const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out,
                     const uint8_t tag[16]);

/* Random bytes for keys, salts and IVs. */
void crypto_random(void *out, size_t len);

/* Equal without a data-dependent time; clearing that the compiler keeps. */
bool crypto_equal(const void *a, const void *b, size_t len);
void crypto_wipe(void *p, size_t len);

#endif
