/*
 * linksec.h — pairing and encryption for PDA Link over Wi-Fi (docs/link.md "Over Wi-Fi").
 *
 * Shared by the device (os/linknet.c), the simulator's fake computer and Almanac Desktop, so
 * both ends run the same code. No HAL: random bytes come from the caller.
 *
 * Pairing is numeric comparison, as Bluetooth's Secure Connections: X25519 keys swapped, the
 * device commits to its nonce before it sees the computer's, then both show a 6-digit code from
 * both keys and nonces and the user checks they are the same. A go-between would have to guess
 * the code (one chance in a million), since the commitment stops it trying keys until one
 * fits. The pairing key that both keep comes from the shared secret.
 *
 * Each connection then starts a session: fresh nonces from both ends, a key each way from the
 * pairing key, and every message sealed with AES-256-GCM, its IV a count of messages, so
 * nothing can be replayed, reordered or changed.
 */
#ifndef PDA_OS_LINKSEC_H
#define PDA_OS_LINKSEC_H

#include <stdbool.h>
#include <stdint.h>

#define LINKSEC_KEY    32
#define LINKSEC_NONCE  16
#define LINKSEC_TAG    16
#define LINKSEC_RANDOM (LINKSEC_KEY + LINKSEC_NONCE) /* bytes linksec_pair_begin takes */
#define LINKSEC_ID     8                            /* a device's or computer's id, in bytes */

typedef struct {
    bool device;                    /* this end is the Almanac */
    uint8_t secret[LINKSEC_KEY];    /* this end's X25519 secret */
    uint8_t pub[LINKSEC_KEY];       /* and public key */
    uint8_t peer[LINKSEC_KEY];      /* the other end's public key */
    uint8_t nonce[LINKSEC_NONCE];   /* this end's */
    uint8_t peer_nonce[LINKSEC_NONCE];
    uint8_t commit[32];             /* the device's commitment (made, or received) */
    uint8_t shared[LINKSEC_KEY];    /* X25519 of the two */
    bool have_peer, have_nonce;
} linksec_pair_t;

/* A new pairing: keys and the nonce from `rnd` (LINKSEC_RANDOM random bytes). */
void linksec_pair_begin(linksec_pair_t *p, bool device, const uint8_t rnd[LINKSEC_RANDOM]);
/* The other end's public key; false if it is a bad one. On the device, also makes the
 * commitment (p->commit) to send with its key. */
bool linksec_pair_peer(linksec_pair_t *p, const uint8_t peer[LINKSEC_KEY]);
/* The computer, given the device's commitment with its key: keep it for the check. */
void linksec_pair_commit(linksec_pair_t *p, const uint8_t commit[32]);
/* The other end's nonce. On the computer, false if it does not match the commitment (a
 * go-between, or a broken device: stop). */
bool linksec_pair_nonce(linksec_pair_t *p, const uint8_t peer_nonce[LINKSEC_NONCE]);
/* The 6-digit code to show (0 to 999999), once both nonces are known. */
uint32_t linksec_pair_code(const linksec_pair_t *p);
/* The pairing key to keep, once the user said the codes match. */
void linksec_pair_key(const linksec_pair_t *p, uint8_t key[LINKSEC_KEY]);
/* Wipes the secrets. */
void linksec_pair_end(linksec_pair_t *p);

typedef struct {
    uint8_t tx[LINKSEC_KEY], rx[LINKSEC_KEY];
    uint64_t n_tx, n_rx;
} linksec_session_t;

/* A session from the pairing key and both nonces (the computer's first). */
void linksec_session(linksec_session_t *s, const uint8_t key[LINKSEC_KEY],
                     const uint8_t nonce_pc[LINKSEC_NONCE],
                     const uint8_t nonce_dev[LINKSEC_NONCE], bool device);
/* Seals len bytes into out (len + LINKSEC_TAG bytes; out may be in). Returns the length. */
int linksec_seal(linksec_session_t *s, const uint8_t *in, int len, uint8_t *out);
/* Opens a sealed message into out; its length, or -1 if it was changed, replayed or is not
 * from this session (then the connection should end). */
int linksec_open(linksec_session_t *s, const uint8_t *in, int len, uint8_t *out);
void linksec_session_end(linksec_session_t *s);

/* Hex helpers for the messages: n bytes to 2n digits plus a 0; and back (false if bad). */
void linksec_hex(const uint8_t *in, int n, char *out);
bool linksec_unhex(const char *in, uint8_t *out, int n);

#endif
