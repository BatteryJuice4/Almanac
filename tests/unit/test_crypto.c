/* test_crypto.c — os/crypto.c against vectors from independent implementations (Python's
 * hashlib/hmac and the cryptography package, which is OpenSSL; tests/unit/crypto_vec.h,
 * made by tools/mkcryptovec.py), NIST's GCM test cases 13 and 14, opening with a changed
 * byte, sealing in place, and random bytes. */
#include <stdio.h>
#include <string.h>

#include "os/crypto.h"
#include "test.h"

#include "crypto_vec.h"

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))

static uint8_t g_buf[1024], g_out[1024];

static void test_hmac(void)
{
    for (int i = 0; i < N(HMACV); i++) {
        uint8_t out[32];
        crypto_hmac_sha256(HMACV[i].k, (size_t)HMACV[i].kl, HMACV[i].d, (size_t)HMACV[i].dl, out);
        CHECK(memcmp(out, HMACV[i].out, 32) == 0);
    }
}

static void test_pbkdf2(void)
{
    for (int i = 0; i < N(PBKV); i++) {
        uint8_t out[64];
        crypto_pbkdf2(PBKV[i].p, (size_t)PBKV[i].pl, PBKV[i].s, (size_t)PBKV[i].sl, PBKV[i].it,
                      out, (size_t)PBKV[i].ol);
        CHECK(memcmp(out, PBKV[i].out, (size_t)PBKV[i].ol) == 0);
    }
}

static void test_gcm(void)
{
    /* NIST GCM test cases 13 and 14 (AES-256, zero key and IV) */
    static const uint8_t zero[32] = {0};
    uint8_t tag[16];
    crypto_gcm_seal(zero, zero, NULL, 0, NULL, 0, NULL, tag);
    CHECK(memcmp(tag, "\x53\x0f\x8a\xfb\xc7\x45\x36\xb9\xa9\x63\xb4\xf1\xc4\xcb\x73\x8b", 16) == 0);
    crypto_gcm_seal(zero, zero, NULL, 0, zero, 16, g_out, tag);
    CHECK(memcmp(g_out, "\xce\xa7\x40\x3d\x4d\x60\x6b\x6e\x07\x4e\xc5\xd3\xba\xf3\x9d\x18", 16) == 0);
    CHECK(memcmp(tag, "\xd0\xd1\xc8\xa7\x99\x99\x6b\xf0\x26\x5b\x98\xb5\xd4\x8a\xb9\x19", 16) == 0);

    for (int i = 0; i < N(GCMV); i++) {
        size_t len = (size_t)GCMV[i].pl;
        const uint8_t *key = (const uint8_t *)GCMV[i].k, *iv = (const uint8_t *)GCMV[i].iv;
        crypto_gcm_seal(key, iv, GCMV[i].a, (size_t)GCMV[i].al, GCMV[i].p, len, g_out, tag);
        CHECK(memcmp(g_out, GCMV[i].ct, len) == 0);
        CHECK(memcmp(tag, GCMV[i].tag, 16) == 0);
        /* open, then in place */
        memset(g_buf, 0xAA, sizeof g_buf);
        CHECK(crypto_gcm_open(key, iv, GCMV[i].a, (size_t)GCMV[i].al, GCMV[i].ct, len, g_buf,
                              (const uint8_t *)GCMV[i].tag));
        CHECK(memcmp(g_buf, GCMV[i].p, len) == 0);
        memcpy(g_buf, GCMV[i].p, len);
        crypto_gcm_seal(key, iv, GCMV[i].a, (size_t)GCMV[i].al, g_buf, len, g_buf, tag);
        CHECK(memcmp(g_buf, GCMV[i].ct, len) == 0);
        CHECK(crypto_gcm_open(key, iv, GCMV[i].a, (size_t)GCMV[i].al, g_buf, len, g_buf, tag));
        CHECK(memcmp(g_buf, GCMV[i].p, len) == 0);
        /* a changed byte anywhere is refused and gives nothing back */
        if (len) {
            memcpy(g_buf, GCMV[i].ct, len);
            g_buf[len / 2] ^= 1;
            CHECK(!crypto_gcm_open(key, iv, GCMV[i].a, (size_t)GCMV[i].al, g_buf, len, g_out,
                                   (const uint8_t *)GCMV[i].tag));
            int zeros = 1;
            for (size_t k = 0; k < len; k++) {
                zeros &= g_out[k] == 0;
            }
            CHECK(zeros);
        }
        memcpy(tag, GCMV[i].tag, 16);
        tag[15] ^= 0x80;
        CHECK(!crypto_gcm_open(key, iv, GCMV[i].a, (size_t)GCMV[i].al, GCMV[i].ct, len, g_out,
                               tag));
        if (GCMV[i].al) { /* the associated data counts too */
            uint8_t aad[64];
            memcpy(aad, GCMV[i].a, (size_t)GCMV[i].al);
            aad[0] ^= 1;
            CHECK(!crypto_gcm_open(key, iv, aad, (size_t)GCMV[i].al, GCMV[i].ct, len, g_out,
                                   (const uint8_t *)GCMV[i].tag));
        }
    }
}

static void test_random(void)
{
    uint8_t a[64], b[64];
    memset(a, 0, sizeof a);
    memset(b, 0, sizeof b);
    crypto_random(a, sizeof a);
    crypto_random(b, sizeof b);
    CHECK(memcmp(a, b, sizeof a) != 0);
    int counts[256] = {0}, most = 0;
    for (int r = 0; r < 64; r++) {
        crypto_random(g_buf, 1024);
        for (int i = 0; i < 1024; i++) {
            counts[g_buf[i]]++;
        }
    }
    for (int i = 0; i < 256; i++) {
        most = counts[i] > most ? counts[i] : most;
    }
    CHECK(most < 400); /* 256 on average: a stuck generator would be far off */
    CHECK(crypto_equal("abc", "abc", 3));
    CHECK(!crypto_equal("abc", "abd", 3));
}

int main(void)
{
    test_hmac();
    test_pbkdf2();
    test_gcm();
    test_random();
    TEST_MAIN_END();
}
