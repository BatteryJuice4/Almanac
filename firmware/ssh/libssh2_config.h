/*
 * libssh2_config.h — libssh2 1.11.1 (third_party/libssh2) for the Terminal's SSH, on the
 * device and in the simulator alike (docs/terminal.md "SSH").
 *
 * The crypto is mbedTLS 3.6, the firmware's own (port/rp2350/net/mbedtls_config.h). There are no
 * sockets: the Terminal gives libssh2 send/recv callbacks over hal_net_* and runs it
 * non-blocking, so poll()/select() are never needed. libssh2's default send()/recv()
 * callbacks are renamed to stubs (firmware/ssh/ssh_port.c) that fail if ever called.
 */
#ifndef PDA_LIBSSH2_CONFIG_H
#define PDA_LIBSSH2_CONFIG_H

#include <stddef.h>
#include <sys/types.h>

#define LIBSSH2_MBEDTLS 1
#define HAVE_SNPRINTF 1
#define HAVE_INTTYPES_H 1
#define HAVE_STRTOLL 1
#define HAVE_UNISTD_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_O_NONBLOCK 1
#if __has_include(<sys/uio.h>)
#define HAVE_SYS_UIO_H 1
#else
struct iovec { /* for the signing functions' vectors */
    void *iov_base;
    size_t iov_len;
};
#endif

/* Not wanted: old ciphers and compression. */
#define LIBSSH2_NO_DSA 1
#define LIBSSH2_NO_BLOWFISH 1
#define LIBSSH2_NO_RC4 1
#define LIBSSH2_NO_CAST 1
#define LIBSSH2_NO_3DES 1
#define LIBSSH2_NO_HMAC_RIPEMD 1
#define LIBSSH2_NO_MD5 1
#define LIBSSH2_NO_MD5_PEM 1
#define LIBSSH2_NO_AES_CBC 1

/* No sockets: these names only appear in libssh2's unused default callbacks (and as
 * the session's field names, renamed alike). */
#define recv pda_ssh_nosock_recv
#define send pda_ssh_nosock_send
ssize_t pda_ssh_nosock_recv(int s, void *buf, size_t len, int flags);
ssize_t pda_ssh_nosock_send(int s, const void *buf, size_t len, int flags);
/* Only blocking sessions wait in select(); ours never block. */
#define select pda_ssh_noselect
int pda_ssh_noselect(int n, void *r, void *w, void *e, void *timeout);

/* mbedtls.c reads key files by name for libssh2's *_fromfile functions, which we never
 * call; the firmware has no MBEDTLS_FS_IO, so this stub fails. */
struct mbedtls_pk_context;
int pda_ssh_pk_parse_keyfile(struct mbedtls_pk_context *ctx, const char *path, const char *pwd,
                             ...);
#define mbedtls_pk_parse_keyfile pda_ssh_pk_parse_keyfile

/* libssh2 times keepalives and its reply timeouts with time(). Ours counts seconds since
 * start (hal_time_ms): it never jumps when the clock is set, and the simulator's scripts
 * move it. */
#include <time.h>
time_t pda_ssh_time(time_t *t);
#define time(t) pda_ssh_time(t)

#endif
