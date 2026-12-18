/*
 * test_linksec.c — X25519 against RFC 7748's vectors, and PDA Link's Wi-Fi pairing and
 * sealing (os/linksec.c): both ends agree, a go-between is caught, changed or replayed
 * messages are refused.
 */
#include <stdio.h>
#include <string.h>

#include "os/linksec.h"
#include "os/x25519.h"

static int s_fail;

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                    \
            s_fail++;                                                                              \
        }                                                                                          \
    } while (0)

static void unhex(const char *h, uint8_t *out)
{
    CHECK(linksec_unhex(h, out, (int)strlen(h) / 2));
}

static void test_rfc7748(void)
{
    uint8_t k[32], u[32], out[32], want[32];
    /* 5.2, the first vector */
    unhex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", k);
    unhex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", u);
    unhex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552", want);
    CHECK(x25519(out, k, u));
    CHECK(memcmp(out, want, 32) == 0);
    /* the second: u with its top bit set (it is left out) */
    unhex("4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d", k);
    unhex("e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493", u);
    unhex("95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957", want);
    CHECK(x25519(out, k, u));
    CHECK(memcmp(out, want, 32) == 0);
    /* 6.1: Alice and Bob */
    uint8_t a[32], b[32], pa[32], pb[32], s1[32], s2[32];
    unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a);
    unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", b);
    x25519_public(pa, a);
    x25519_public(pb, b);
    unhex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", want);
    CHECK(memcmp(pa, want, 32) == 0);
    unhex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f", want);
    CHECK(memcmp(pb, want, 32) == 0);
    CHECK(x25519(s1, a, pb) && x25519(s2, b, pa));
    unhex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", want);
    CHECK(memcmp(s1, want, 32) == 0 && memcmp(s2, want, 32) == 0);
    /* 5.2's iteration, 1,000 times */
    uint8_t kk[32] = {9}, uu[32] = {9}, t[32];
    for (int i = 0; i < 1000; i++) {
        x25519(t, kk, uu);
        memcpy(uu, kk, 32);
        memcpy(kk, t, 32);
    }
    unhex("684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51", want);
    CHECK(memcmp(kk, want, 32) == 0);
    /* a small-order point gives zeros: refused */
    static const uint8_t zero[32];
    CHECK(!x25519(out, a, zero));
}

static void rnd(uint8_t *out, int n, uint8_t seed)
{
    for (int i = 0; i < n; i++) {
        out[i] = (uint8_t)(seed * 31 + i * 7 + (i * i) % 13);
    }
}

/* One pairing; returns the codes shown at each end. */
static void pair(linksec_pair_t *dev, linksec_pair_t *pc, uint8_t sd, uint8_t sp)
{
    uint8_t r[LINKSEC_RANDOM];
    rnd(r, sizeof(r), sd);
    linksec_pair_begin(dev, true, r);
    rnd(r, sizeof(r), sp);
    linksec_pair_begin(pc, false, r);
}

static void test_pairing(void)
{
    linksec_pair_t dev, pc;
    pair(&dev, &pc, 1, 2);
    /* pc -> dev: key; dev -> pc: key + commit; pc -> dev: nonce; dev -> pc: nonce */
    CHECK(linksec_pair_peer(&dev, pc.pub));
    CHECK(linksec_pair_peer(&pc, dev.pub));
    linksec_pair_commit(&pc, dev.commit);
    CHECK(linksec_pair_nonce(&dev, pc.nonce));
    CHECK(linksec_pair_nonce(&pc, dev.nonce));
    uint32_t c1 = linksec_pair_code(&dev), c2 = linksec_pair_code(&pc);
    CHECK(c1 == c2 && c1 < 1000000);
    uint8_t k1[32], k2[32];
    linksec_pair_key(&dev, k1);
    linksec_pair_key(&pc, k2);
    CHECK(memcmp(k1, k2, 32) == 0);

    /* A device whose nonce does not match its commitment is caught by the computer. */
    linksec_pair_t d2, p2;
    pair(&d2, &p2, 3, 4);
    CHECK(linksec_pair_peer(&d2, p2.pub) && linksec_pair_peer(&p2, d2.pub));
    linksec_pair_commit(&p2, d2.commit);
    uint8_t other[LINKSEC_NONCE];
    memcpy(other, d2.nonce, sizeof(other));
    other[0] ^= 1;
    CHECK(!linksec_pair_nonce(&p2, other));

    /* A go-between with its own keys on each side: the two codes differ (here, and in all but
     * one try in a million). */
    linksec_pair_t mdev, mpc; /* Mallory as a device to the computer, as a computer to the device */
    pair(&dev, &pc, 5, 6);
    pair(&mdev, &mpc, 7, 8);
    CHECK(linksec_pair_peer(&mdev, pc.pub) && linksec_pair_peer(&pc, mdev.pub));
    linksec_pair_commit(&pc, mdev.commit);
    CHECK(linksec_pair_peer(&dev, mpc.pub) && linksec_pair_peer(&mpc, dev.pub));
    linksec_pair_commit(&mpc, dev.commit);
    CHECK(linksec_pair_nonce(&dev, mpc.nonce) && linksec_pair_nonce(&mpc, dev.nonce));
    CHECK(linksec_pair_nonce(&mdev, pc.nonce) && linksec_pair_nonce(&pc, mdev.nonce));
    CHECK(linksec_pair_code(&dev) != linksec_pair_code(&pc));

    /* Sessions */
    uint8_t npc[16], ndev[16];
    rnd(npc, 16, 9);
    rnd(ndev, 16, 10);
    linksec_session_t sd, sp;
    linksec_session(&sd, k1, npc, ndev, true);
    linksec_session(&sp, k2, npc, ndev, false);
    const char *msg = "PDA-LINK 1\nop: hello\n\n";
    uint8_t buf[128], out[128], copy[128];
    int n = linksec_seal(&sp, (const uint8_t *)msg, (int)strlen(msg), buf);
    CHECK(n == (int)strlen(msg) + LINKSEC_TAG);
    memcpy(copy, buf, (size_t)n);
    CHECK(linksec_open(&sd, buf, n, out) == (int)strlen(msg) && !memcmp(out, msg, strlen(msg)));
    CHECK(linksec_open(&sd, copy, n, out) < 0); /* replayed */
    n = linksec_seal(&sd, (const uint8_t *)"ok", 2, buf);
    buf[0] ^= 1;
    CHECK(linksec_open(&sp, buf, n, out) < 0); /* changed */
    linksec_session_t wrong;
    k1[0] ^= 1;
    linksec_session(&wrong, k1, npc, ndev, true);
    n = linksec_seal(&wrong, (const uint8_t *)"hi", 2, buf);
    linksec_session_t sp2;
    linksec_session(&sp2, k2, npc, ndev, false);
    CHECK(linksec_open(&sp2, buf, n, out) < 0); /* another key */
}

int main(void)
{
    test_rfc7748();
    test_pairing();
    if (s_fail) {
        printf("%d failed\n", s_fail);
        return 1;
    }
    printf("ok\n");
    return 0;
}
