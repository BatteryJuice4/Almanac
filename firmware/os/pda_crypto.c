/* pda_crypto.c — pda.h revision 21: cryptography for apps, on os/crypto.c; revision 64's keys
 * kept in the device. */
#include <stdio.h>
#include <string.h>

#include "os/crypto.h"
#include "os/fs.h"
#include "os/pda_rt.h"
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

/* The device's secret, made the first time an app asks. Only here: never on the card, in a
 * backup or shown to an app (an app gets a key made from it and the app's id). */
#define DEVICE_KEY_FILE "/flash/appkey.bin"

static int device_key(uint8_t key[32])
{
    char buf[33];
    int n = fs_read_file(DEVICE_KEY_FILE, buf, sizeof(buf));
    if (n == 32) {
        memcpy(key, buf, 32);
        crypto_wipe(buf, sizeof(buf));
        return 0;
    }
    if (n < 0 && n != HAL_FS_ENOENT) {
        return PDA_E_IO; /* it may be there: never replaced because of a failed read */
    }
    crypto_random(key, 32);
    fs_writer_t w;
    if (fs_writer_open(&w, DEVICE_KEY_FILE) < 0) {
        return PDA_E_IO;
    }
    fs_writer_put(&w, (const char *)key, 32);
    return fs_writer_commit(&w) < 0 ? PDA_E_IO : 0;
}

int pda_app_key(uint8_t *out)
{
    if (!out) {
        return PDA_E_INVAL;
    }
    const char *id = pda_rt_id();
    if (!id[0]) {
        return PDA_E_DENIED;
    }
    uint8_t key[32];
    int rc = device_key(key);
    if (rc == 0) {
        char label[96];
        int n = snprintf(label, sizeof(label), "almanac app key 1:%s", id);
        crypto_hmac_sha256(key, sizeof(key), label, (size_t)n, out);
    }
    crypto_wipe(key, sizeof(key));
    return rc;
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
