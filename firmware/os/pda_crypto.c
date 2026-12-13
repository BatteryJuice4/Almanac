/* pda_crypto.c — pda.h revision 21: cryptography for apps, on os/crypto.c. */
#include "os/crypto.h"
#include "os/screenpic.h"
#include "pda.h"

/* A pointer is needed only when there are bytes to read or write. */
#define OK_PTR(p, n) ((p) != NULL || (n) == 0)

int pda_random_bytes(void *out, size_t len)
{
    if (len > PDA_RANDOM_MAX || !OK_PTR(out, len)) {
        return PDA_E_INVAL;
    }
    crypto_random(out, len);
    return 0;
}

int pda_sha256(const void *data, size_t len, uint8_t *out)
{
    if (!OK_PTR(data, len) || !out) {
        return PDA_E_INVAL;
    }
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, data, len);
    sha256_final(&s, out);
    return 0;
}

int pda_hmac_sha256(const void *key, size_t klen, const void *data, size_t len,
                    uint8_t *out)
{
    if (!OK_PTR(key, klen) || !OK_PTR(data, len) || !out) {
        return PDA_E_INVAL;
    }
    crypto_hmac_sha256(key, klen, data, len, out);
    return 0;
}

int pda_pbkdf2_sha256(const void *password, size_t plen, const void *salt, size_t slen,
                      uint32_t iterations, uint8_t *out, size_t outlen)
{
    if (!OK_PTR(password, plen) || !OK_PTR(salt, slen) || !out || outlen == 0 ||
        outlen > 1024 || iterations == 0 || iterations > PDA_PBKDF2_MAX_ITERATIONS) {
        return PDA_E_INVAL;
    }
    crypto_pbkdf2(password, plen, salt, slen, iterations, out, outlen);
    return 0;
}

int pda_aes_gcm_seal(const uint8_t *key, const uint8_t *iv, const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out, uint8_t *tag)
{
    if (!key || !iv || !tag || !OK_PTR(aad, aadlen) || !OK_PTR(in, len) || !OK_PTR(out, len)) {
        return PDA_E_INVAL;
    }
    crypto_gcm_seal(key, iv, aad, aadlen, in, len, out, tag);
    return 0;
}

int pda_aes_gcm_open(const uint8_t *key, const uint8_t *iv, const void *aad,
                     size_t aadlen, const void *in, size_t len, void *out,
                     const uint8_t *tag)
{
    if (!key || !iv || !tag || !OK_PTR(aad, aadlen) || !OK_PTR(in, len) || !OK_PTR(out, len)) {
        return PDA_E_INVAL;
    }
    if (!crypto_gcm_open(key, iv, aad, aadlen, in, len, out, tag)) {
        return PDA_E_AUTH;
    }
    screenpic_secret(); /* what was encrypted is likely to be shown */
    return 0;
}

void pda_wipe(void *p, size_t len)
{
    if (p) {
        crypto_wipe(p, len);
    }
}
