/*
 * net_tls.h — the TLS client's settings and trusted roots (board/net_pico.c), kept apart
 * from lwIP and FreeRTOS so tests/unit/test_tls.c checks them on the PC with the same
 * mbedTLS configuration (board/net/mbedtls_config.h) against an OpenSSL server.
 */
#ifndef PDA_NET_TLS_H
#define PDA_NET_TLS_H

#include <stdint.h>

#include "ca_roots.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ssl.h"

/* The roots to trust: the device uses Mozilla's list (ca_roots.c); tests their own. */
typedef struct {
    const ca_root_t *roots;
    int count;
    const uint8_t *der;
} net_tls_roots_t;

extern const net_tls_roots_t net_tls_mozilla;

/* Sets up a client configuration: TLS 1.2 or later, the server's certificate always
 * checked against `roots` (found by subject name, parsed only when needed). 0 or an
 * mbedTLS error. */
int net_tls_config(mbedtls_ssl_config *conf, mbedtls_ctr_drbg_context *drbg,
                   const net_tls_roots_t *roots);

/* What a failed certificate check means, as a HAL_NET_E_* (hal.h). */
int net_tls_cert_error(uint32_t verify_flags);

#endif
