/*
 * net_tls.c — the TLS client's settings and the trusted-root lookup (net_tls.h).
 */
#include "net_tls.h"

#include <string.h>

#include "hal.h"
#include "mbedtls/platform.h"
#include "mbedtls/x509_crt.h"

const net_tls_roots_t net_tls_mozilla = {ca_roots, 0, ca_roots_der};

/* mbedTLS asks for the trusted roots that may have signed `child`: those whose subject is
 * child's issuer, compared byte for byte (certificates copy their issuer's name). Each is
 * parsed without a copy: its DER stays where it is (flash on the device). */
static int ca_callback(void *ctx, mbedtls_x509_crt const *child, mbedtls_x509_crt **out)
{
    const net_tls_roots_t *t = ctx;
    int count = t == &net_tls_mozilla ? ca_roots_count : t->count;
    mbedtls_x509_crt *list = NULL;
    for (int i = 0; i < count; i++) {
        const ca_root_t *r = &t->roots[i];
        if (r->subj_len != child->issuer_raw.len ||
            memcmp(t->der + r->subj_off, child->issuer_raw.p, r->subj_len) != 0)
            continue;
        if (!list) {
            list = mbedtls_calloc(1, sizeof(*list));
            if (!list)
                return MBEDTLS_ERR_X509_ALLOC_FAILED;
            mbedtls_x509_crt_init(list);
        }
        mbedtls_x509_crt_parse_der_nocopy(list, t->der + r->off, r->len);
    }
    if (list && list->raw.p == NULL) { /* none parsed */
        mbedtls_x509_crt_free(list);
        mbedtls_free(list);
        list = NULL;
    }
    *out = list;
    return 0;
}

int net_tls_config(mbedtls_ssl_config *conf, mbedtls_ctr_drbg_context *drbg,
                   const net_tls_roots_t *roots)
{
    int r = mbedtls_ssl_config_defaults(conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT);
    if (r != 0)
        return r;
    mbedtls_ssl_conf_authmode(conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_cb(conf, ca_callback, (void *)roots);
    mbedtls_ssl_conf_rng(conf, mbedtls_ctr_drbg_random, drbg);
    mbedtls_ssl_conf_min_tls_version(conf, MBEDTLS_SSL_VERSION_TLS1_2);
    return 0;
}

int net_tls_cert_error(uint32_t f)
{
    if (f & MBEDTLS_X509_BADCERT_CN_MISMATCH)
        return HAL_NET_E_CERT_NAME;
    if (f & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
        return HAL_NET_E_CERT_DATE;
    return HAL_NET_E_CERT;
}
