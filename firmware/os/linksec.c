/*
 * linksec.c — PDA Link's pairing and sealing over Wi-Fi (linksec.h, docs/link.md).
 *
 *   commit = HMAC(nonce_dev, "almanac-commit" | pub_dev | pub_pc)
 *   code   = first 4 bytes of SHA-256("almanac-code" | pub_pc | pub_dev | nonce_pc | nonce_dev)
 *            as a big-endian number, mod 1,000,000
 *   key    = HMAC(shared, "almanac-pair" | pub_pc | pub_dev | nonce_pc | nonce_dev)
 *   session keys: HMAC(key, "almanac-pc" | nonce_pc | nonce_dev) from the computer,
 *                 HMAC(key, "almanac-dev" | nonce_pc | nonce_dev) from the device
 *   IV     = 4 zero bytes and the message count, 8 bytes little-endian
 */
#include "os/linksec.h"

#include <string.h>

#include "os/crypto.h"
#include "os/sha256.h"
#include "os/x25519.h"

void linksec_pair_begin(linksec_pair_t *p, bool device, const uint8_t rnd[LINKSEC_RANDOM])
{
    memset(p, 0, sizeof(*p));
    p->device = device;
    memcpy(p->secret, rnd, LINKSEC_KEY);
    memcpy(p->nonce, rnd + LINKSEC_KEY, LINKSEC_NONCE);
    x25519_public(p->pub, p->secret);
}

static void make_commit(const linksec_pair_t *p, const uint8_t *nonce_dev, const uint8_t *pub_dev,
                        const uint8_t *pub_pc, uint8_t out[32])
{
    crypto_hmac_t h;
    crypto_hmac_init(&h, nonce_dev, LINKSEC_NONCE);
    crypto_hmac_update(&h, "almanac-commit", 14);
    crypto_hmac_update(&h, pub_dev, LINKSEC_KEY);
    crypto_hmac_update(&h, pub_pc, LINKSEC_KEY);
    crypto_hmac_final(&h, out);
    (void)p;
}

bool linksec_pair_peer(linksec_pair_t *p, const uint8_t peer[LINKSEC_KEY])
{
    memcpy(p->peer, peer, LINKSEC_KEY);
    if (!x25519(p->shared, p->secret, p->peer)) {
        return false;
    }
    p->have_peer = true;
    if (p->device) {
        make_commit(p, p->nonce, p->pub, p->peer, p->commit);
    }
    return true;
}

void linksec_pair_commit(linksec_pair_t *p, const uint8_t commit[32])
{
    memcpy(p->commit, commit, 32);
}

bool linksec_pair_nonce(linksec_pair_t *p, const uint8_t peer_nonce[LINKSEC_NONCE])
{
    if (!p->have_peer) {
        return false;
    }
    memcpy(p->peer_nonce, peer_nonce, LINKSEC_NONCE);
    if (!p->device) {
        uint8_t c[32];
        make_commit(p, p->peer_nonce, p->peer, p->pub, c);
        if (!crypto_equal(c, p->commit, 32)) {
            return false;
        }
    }
    p->have_nonce = true;
    return true;
}

/* pub_pc | pub_dev | nonce_pc | nonce_dev, after a label, into h */
static void transcript(const linksec_pair_t *p, crypto_hmac_t *h, sha256_t *s)
{
    const uint8_t *pub_pc = p->device ? p->peer : p->pub;
    const uint8_t *pub_dev = p->device ? p->pub : p->peer;
    const uint8_t *n_pc = p->device ? p->peer_nonce : p->nonce;
    const uint8_t *n_dev = p->device ? p->nonce : p->peer_nonce;
    const uint8_t *parts[4] = {pub_pc, pub_dev, n_pc, n_dev};
    const int lens[4] = {LINKSEC_KEY, LINKSEC_KEY, LINKSEC_NONCE, LINKSEC_NONCE};
    for (int i = 0; i < 4; i++) {
        if (h) {
            crypto_hmac_update(h, parts[i], (size_t)lens[i]);
        } else {
            sha256_update(s, parts[i], (size_t)lens[i]);
        }
    }
}

uint32_t linksec_pair_code(const linksec_pair_t *p)
{
    sha256_t s;
    uint8_t d[32];
    sha256_init(&s);
    sha256_update(&s, "almanac-code", 12);
    transcript(p, NULL, &s);
    sha256_final(&s, d);
    uint32_t v = (uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 | (uint32_t)d[2] << 8 | d[3];
    return v % 1000000u;
}

void linksec_pair_key(const linksec_pair_t *p, uint8_t key[LINKSEC_KEY])
{
    crypto_hmac_t h;
    crypto_hmac_init(&h, p->shared, LINKSEC_KEY);
    crypto_hmac_update(&h, "almanac-pair", 12);
    transcript(p, &h, NULL);
    crypto_hmac_final(&h, key);
}

void linksec_pair_end(linksec_pair_t *p)
{
    crypto_wipe(p, sizeof(*p));
}

static void session_key(const uint8_t key[LINKSEC_KEY], const char *label, const uint8_t *npc,
                        const uint8_t *ndev, uint8_t out[LINKSEC_KEY])
{
    crypto_hmac_t h;
    crypto_hmac_init(&h, key, LINKSEC_KEY);
    crypto_hmac_update(&h, label, strlen(label));
    crypto_hmac_update(&h, npc, LINKSEC_NONCE);
    crypto_hmac_update(&h, ndev, LINKSEC_NONCE);
    crypto_hmac_final(&h, out);
}

void linksec_session(linksec_session_t *s, const uint8_t key[LINKSEC_KEY],
                     const uint8_t nonce_pc[LINKSEC_NONCE],
                     const uint8_t nonce_dev[LINKSEC_NONCE], bool device)
{
    memset(s, 0, sizeof(*s));
    session_key(key, device ? "almanac-dev" : "almanac-pc", nonce_pc, nonce_dev, s->tx);
    session_key(key, device ? "almanac-pc" : "almanac-dev", nonce_pc, nonce_dev, s->rx);
}

static void iv_of(uint64_t n, uint8_t iv[12])
{
    memset(iv, 0, 12);
    for (int i = 0; i < 8; i++) {
        iv[4 + i] = (uint8_t)(n >> (8 * i));
    }
}

int linksec_seal(linksec_session_t *s, const uint8_t *in, int len, uint8_t *out)
{
    uint8_t iv[12];
    iv_of(s->n_tx++, iv);
    crypto_gcm_seal(s->tx, iv, NULL, 0, in, (size_t)len, out, out + len);
    return len + LINKSEC_TAG;
}

int linksec_open(linksec_session_t *s, const uint8_t *in, int len, uint8_t *out)
{
    if (len < LINKSEC_TAG) {
        return -1;
    }
    uint8_t iv[12];
    iv_of(s->n_rx, iv);
    int n = len - LINKSEC_TAG;
    if (!crypto_gcm_open(s->rx, iv, NULL, 0, in, (size_t)n, out, in + n)) {
        return -1;
    }
    s->n_rx++;
    return n;
}

void linksec_session_end(linksec_session_t *s)
{
    crypto_wipe(s, sizeof(*s));
}

void linksec_hex(const uint8_t *in, int n, char *out)
{
    static const char d[] = "0123456789abcdef";
    for (int i = 0; i < n; i++) {
        out[2 * i] = d[in[i] >> 4];
        out[2 * i + 1] = d[in[i] & 15];
    }
    out[2 * n] = '\0';
}

static int hexval(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

bool linksec_unhex(const char *in, uint8_t *out, int n)
{
    if ((int)strlen(in) != 2 * n) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        int a = hexval(in[2 * i]), b = hexval(in[2 * i + 1]);
        if (a < 0 || b < 0) {
            return false;
        }
        out[i] = (uint8_t)(a << 4 | b);
    }
    return true;
}
