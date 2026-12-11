/* test_ed25519.c — SHA-512 and Ed25519 checking (os/sha512.c, os/ed25519.c) against an
 * independent implementation's vectors (tools/mked25519vec.py: Python's cryptography,
 * OpenSSL underneath, and hashlib): good signatures pass; a changed message, a changed R,
 * S + L, another key and a key that is not a point fail. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "os/ed25519.h"
#include "os/sha512.h"
#include "test.h"

#include "ed25519_vectors.h"

#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))

static void test_sha512(void)
{
    for (int i = 0; i < COUNT(SHA512_VEC); i++) {
        uint8_t d[64];
        sha512(SHA512_VEC[i].msg, (size_t)SHA512_VEC[i].len, d);
        CHECK(memcmp(d, SHA512_VEC[i].digest, 64) == 0);
        /* the same in uneven parts */
        sha512_t s;
        sha512_init(&s);
        for (int at = 0; at < SHA512_VEC[i].len; at += 7) {
            int n = SHA512_VEC[i].len - at < 7 ? SHA512_VEC[i].len - at : 7;
            sha512_update(&s, SHA512_VEC[i].msg + at, (size_t)n);
        }
        sha512_final(&s, d);
        CHECK(memcmp(d, SHA512_VEC[i].digest, 64) == 0);
    }
}

static void test_verify(void)
{
    int good = 0, bad = 0;
    for (int i = 0; i < COUNT(ED_VEC); i++) {
        bool ok = ed25519_verify((const uint8_t *)ED_VEC[i].sig, ED_VEC[i].msg,
                                 (size_t)ED_VEC[i].len, (const uint8_t *)ED_VEC[i].pub);
        if (ok != ED_VEC[i].good) {
            printf("vector %d: %s, expected %s\n", i, ok ? "passed" : "failed",
                   ED_VEC[i].good ? "pass" : "fail");
        }
        CHECK(ok == ED_VEC[i].good);
        *(ED_VEC[i].good ? &good : &bad) += 1;
    }
    CHECK(good >= 4 && bad >= 10);
}

int main(void)
{
    test_sha512();
    test_verify();
    TEST_MAIN_END();
}
