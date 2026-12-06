/*
 * ssh_port.c — what libssh2 needs that the Almanac does not have (libssh2_config.h):
 * socket calls, select() and reading key files by name. Never called: the Terminal gives libssh2
 * its own send/recv and keys from memory.
 */
#include <errno.h>
#include <stdarg.h>

#include "libssh2_config.h"

#include <stdint.h>

uint64_t hal_time_ms(void); /* hal/hal.h */

time_t pda_ssh_time(time_t *t)
{
    time_t s = (time_t)(hal_time_ms() / 1000);
    if (t)
        *t = s;
    return s;
}

ssize_t pda_ssh_nosock_recv(int s, void *buf, size_t len, int flags)
{
    (void)s, (void)buf, (void)len, (void)flags;
    errno = ENOTSUP;
    return -1;
}

ssize_t pda_ssh_nosock_send(int s, const void *buf, size_t len, int flags)
{
    (void)s, (void)buf, (void)len, (void)flags;
    errno = ENOTSUP;
    return -1;
}

int pda_ssh_noselect(int n, void *r, void *w, void *e, void *timeout)
{
    (void)n, (void)r, (void)w, (void)e, (void)timeout;
    errno = ENOTSUP;
    return -1;
}

int pda_ssh_pk_parse_keyfile(struct mbedtls_pk_context *ctx, const char *path, const char *pwd,
                             ...)
{
    (void)ctx, (void)path, (void)pwd;
    return -0x3E00; /* MBEDTLS_ERR_PK_FILE_IO_ERROR */
}

/* The same for mbedTLS's key-file reader (MBEDTLS_FS_IO is off). */
int mbedtls_pk_load_file(const char *path, unsigned char **buf, size_t *n);
int mbedtls_pk_load_file(const char *path, unsigned char **buf, size_t *n)
{
    (void)path;
    *buf = NULL;
    *n = 0;
    return -0x3E00; /* MBEDTLS_ERR_PK_FILE_IO_ERROR */
}
