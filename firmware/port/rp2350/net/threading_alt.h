/*
 * threading_alt.h — mbedTLS's mutex type (MBEDTLS_THREADING_ALT, mbedtls_config.h). The
 * functions are given at start-up with mbedtls_threading_set_alt(): FreeRTOS mutexes on
 * the device (port/rp2350/radio_net.c), pthreads on the PC (sim/ssh_sim.c, tests/unit/test_tls.c).
 * Needed because the memory pool is shared: Mail's TLS runs on the network task, the
 * Terminal's SSH on the UI task.
 */
#ifndef PDA_THREADING_ALT_H
#define PDA_THREADING_ALT_H

typedef struct {
    void *m; /* SemaphoreHandle_t or pthread_mutex_t * */
    char ok;
} mbedtls_threading_mutex_t;

#endif
