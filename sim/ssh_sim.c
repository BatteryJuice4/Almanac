/*
 * ssh_sim.c — what the board code gives mbedTLS on the device (port/rp2350/radio_net.c), for the
 * Terminal's SSH in the simulator (libssh2 on the firmware's mbedTLS settings): randomness,
 * the millisecond clock, mutexes (MBEDTLS_THREADING_ALT) and the memory pool, the same
 * 320 KB as the device's, so running out shows up here first.
 */
#ifdef PDA_HAVE_SSH
#include <pthread.h>
#include <stdlib.h>
#include <sys/random.h>
#include <time.h>

#include "mbedtls/memory_buffer_alloc.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/threading.h"

int mbedtls_hardware_poll(void *data, unsigned char *out, size_t len, size_t *olen)
{
    (void)data;
    *olen = getrandom(out, len, 0) == (ssize_t)len ? len : 0;
    return 0;
}

mbedtls_ms_time_t mbedtls_ms_time(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (mbedtls_ms_time_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void mx_init(mbedtls_threading_mutex_t *m)
{
    m->m = malloc(sizeof(pthread_mutex_t));
    m->ok = m->m && pthread_mutex_init(m->m, NULL) == 0;
}

static void mx_free(mbedtls_threading_mutex_t *m)
{
    if (m->ok)
        pthread_mutex_destroy(m->m);
    free(m->m);
    m->m = NULL;
    m->ok = 0;
}

/* As on the device (port/rp2350/radio_net.c): a mutex never set up belongs to an object only
 * one thread uses (libssh2's RSA keys skip mbedtls_rsa_init()). */
static int mx_lock(mbedtls_threading_mutex_t *m)
{
    if (m->ok && pthread_mutex_lock(m->m) != 0)
        return MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
    return 0;
}

static int mx_unlock(mbedtls_threading_mutex_t *m)
{
    if (m->ok && pthread_mutex_unlock(m->m) != 0)
        return MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
    return 0;
}

static unsigned char s_pool[320 * 1024];

/* Before main(): libssh2 may start before any connection. */
__attribute__((constructor)) static void ssh_sim_init(void)
{
    mbedtls_threading_set_alt(mx_init, mx_free, mx_lock, mx_unlock);
    mbedtls_memory_buffer_alloc_init(s_pool, sizeof(s_pool));
}
#endif
