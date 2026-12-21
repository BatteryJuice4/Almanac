/*
 * ssh_util.h — what the Terminal's SSH (apps/terminal/term_ssh.c) and File Transfer's SFTP
 * (apps/transfer) share around libssh2: its memory (the network pool), sending and
 * receiving on a hal_net_* connection, the known hosts in /flash/ssh/known_hosts, and logging
 * in with a key from /flash/ssh/keys. One SSH user at a time (one app runs at a time).
 *
 * Only with PDA_HAVE_SSH; without it nothing here is built.
 */
#ifndef PDA_OS_SSH_UTIL_H
#define PDA_OS_SSH_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if PDA_HAVE_SSH
#include "libssh2.h"

#define SSH_KNOWN_FILE "/flash/ssh/known_hosts"
#define SSH_KEYS_DIR   "/flash/ssh/keys"
#define SSH_FP_MAX     64 /* "SHA256:" and 43 characters, and room */

/* Before a session: the size table for libssh2's blocks, on the app heap. false: no room. */
bool ssh_mem_start(void);

/* A session on connection h, non-blocking, with our memory and I/O. NULL: no memory. */
LIBSSH2_SESSION *ssh_session_new(int h);

/* Frees it without waiting to say goodbye (the connection is closed next). */
void ssh_session_free(LIBSSH2_SESSION *sess);

/* When the server last sent anything (hal_time_ms), for keepalives. */
uint64_t ssh_heard(void);

/* A block of libssh2's memory (for keyboard-interactive answers). */
void *ssh_mem_alloc(size_t n);

/* The server's key: its fingerprint "SHA256:..." into fp, its type ("RSA", "ECDSA",
 * "ED25519") returned. */
const char *ssh_fingerprint(LIBSSH2_SESSION *sess, char fp[SSH_FP_MAX]);

/* The saved fingerprint of host:port, into fp. false: never seen. */
bool ssh_known_find(const char *host, unsigned port, char *fp, int cap);

/* Saves host:port's fingerprint, replacing an old one. */
void ssh_known_save(const char *host, unsigned port, const char *fp);

/* Tries the key /flash/ssh/keys/<key> (with its ".pub" when there is one) and the
 * passphrase `phrase` (may be ""). libssh2's code; LIBSSH2_ERROR_FILE when the key is
 * missing (`missing` set) or could not be read (perhaps it needs a passphrase). */
int ssh_auth_key(LIBSSH2_SESSION *sess, const char *user, const char *key, const char *phrase,
                 bool *missing);

/* Whether the comma-separated list of ways to log in offers `m`. */
bool ssh_offers(const char *methods, const char *m);

/* Base64 without padding, as OpenSSH writes fingerprints. */
void ssh_b64(const uint8_t *in, int n, char *out);
#endif

#endif
