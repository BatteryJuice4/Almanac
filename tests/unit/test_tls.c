/* test_tls.c — the device's TLS client settings (port/rp2350/net_tls.c with
 * port/rp2350/net/mbedtls_config.h, mbedTLS built for the PC) against an OpenSSL server in the
 * same process, joined through memory buffers (no network):
 *   - every root in Mozilla's list (assets/gen/ca_roots.c) parses with this configuration;
 *   - handshakes with ECDSA and RSA server certificates, found through the CA callback,
 *     then data both ways;
 *   - a certificate for another name, from an unknown authority, expired, not valid yet;
 *   - the most memory one connection takes from the pool (MBEDTLS_MEMORY_DEBUG), to check
 *     the device's 160 KB pool for two connections. */
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <string.h>
#include <sys/random.h>
#include <time.h>

#include "hal.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/memory_buffer_alloc.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/threading.h"
#include "mbedtls/x509_crt.h"
#include "net_tls.h"
#include "test.h"

/* What the device's board code provides. */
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

/* Mutexes (MBEDTLS_THREADING_ALT): one thread here, so they only need to work. */
static void mx_init(mbedtls_threading_mutex_t *m)
{
    m->ok = 1;
}
static void mx_free(mbedtls_threading_mutex_t *m)
{
    m->ok = 0;
}
static int mx_lock(mbedtls_threading_mutex_t *m)
{
    return m->ok ? 0 : MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
}
static int mx_unlock(mbedtls_threading_mutex_t *m)
{
    return m->ok ? 0 : MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
}

static time_t s_now;
static mbedtls_time_t fake_time(mbedtls_time_t *t)
{
    if (t)
        *t = s_now;
    return s_now;
}

static unsigned char s_pool[512 * 1024];
static mbedtls_entropy_context s_entropy;
static mbedtls_ctr_drbg_context s_drbg;

/* ---- Certificates made for the test ---------------------------------------------------- */

static EVP_PKEY *key(bool rsa)
{
    return rsa ? EVP_PKEY_Q_keygen(NULL, NULL, "RSA", (size_t)2048)
               : EVP_PKEY_Q_keygen(NULL, NULL, "EC", "P-256");
}

static void ext(X509 *c, X509 *issuer, int nid, const char *v)
{
    X509V3_CTX ctx;
    X509V3_set_ctx(&ctx, issuer, c, NULL, NULL, 0);
    X509_EXTENSION *e = X509V3_EXT_conf_nid(NULL, &ctx, nid, v);
    X509_add_ext(c, e, -1);
    X509_EXTENSION_free(e);
}

/* A certificate for `cn`, valid from now+from to now+to seconds, signed by issuer (NULL:
 * self-signed CA). */
static X509 *cert(const char *cn, EVP_PKEY *k, X509 *issuer, EVP_PKEY *ik, long from, long to)
{
    static long serial = 1;
    X509 *c = X509_new();
    X509_set_version(c, 2);
    ASN1_INTEGER_set(X509_get_serialNumber(c), serial++);
    X509_time_adj_ex(X509_getm_notBefore(c), 0, from, &s_now);
    X509_time_adj_ex(X509_getm_notAfter(c), 0, to, &s_now);
    X509_set_pubkey(c, k);
    X509_NAME *n = X509_NAME_new();
    X509_NAME_add_entry_by_txt(n, "O", MBSTRING_ASC, (const unsigned char *)"Almanac Test", -1, -1,
                               0);
    X509_NAME_add_entry_by_txt(n, "CN", MBSTRING_ASC, (const unsigned char *)cn, -1, -1, 0);
    X509_set_subject_name(c, n);
    X509_set_issuer_name(c, issuer ? X509_get_subject_name(issuer) : n);
    X509_NAME_free(n);
    if (!issuer) {
        ext(c, c, NID_basic_constraints, "critical,CA:TRUE");
        ext(c, c, NID_key_usage, "critical,keyCertSign,cRLSign");
    } else {
        char san[100];
        snprintf(san, sizeof(san), "DNS:%s", cn);
        ext(c, issuer, NID_subject_alt_name, san);
        ext(c, issuer, NID_ext_key_usage, "serverAuth");
    }
    X509_sign(c, issuer ? ik : k, EVP_sha256());
    return c;
}

/* A one-root table for the CA callback. */
static uint8_t s_ca_der[4096];
static ca_root_t s_ca_row;
static net_tls_roots_t s_ca_roots = {&s_ca_row, 1, s_ca_der};

static void trust(X509 *ca)
{
    unsigned char *p = s_ca_der;
    int n = i2d_X509(ca, &p);
    mbedtls_x509_crt c;
    mbedtls_x509_crt_init(&c);
    CHECK_EQ(mbedtls_x509_crt_parse_der(&c, s_ca_der, (size_t)n), 0);
    s_ca_row = (ca_root_t){0, (uint32_t)n, (uint32_t)(c.subject_raw.p - c.raw.p),
                           (uint32_t)c.subject_raw.len};
    mbedtls_x509_crt_free(&c);
}

/* ---- A handshake through memory buffers -------------------------------------------------- */

static BIO *s_to_srv, *s_from_srv;

static int bio_send(void *ctx, const unsigned char *b, size_t n)
{
    (void)ctx;
    return BIO_write(s_to_srv, b, (int)n);
}

static int bio_recv(void *ctx, unsigned char *b, size_t n)
{
    (void)ctx;
    int k = BIO_read(s_from_srv, b, (int)n);
    return k > 0 ? k : MBEDTLS_ERR_SSL_WANT_READ;
}

typedef struct {
    int result;      /* 0, or the mbedTLS error */
    uint32_t verify; /* verify flags */
    char suite[64];
    size_t peak; /* most pool bytes in use */
    bool data_ok;
} run_t;

static run_t handshake(X509 *srv_cert, EVP_PKEY *srv_key, const char *host)
{
    run_t out = {0};
    SSL_CTX *sctx = SSL_CTX_new(TLS_server_method());
    SSL_CTX_use_certificate(sctx, srv_cert);
    SSL_CTX_use_PrivateKey(sctx, srv_key);
    SSL *srv = SSL_new(sctx);
    s_to_srv = BIO_new(BIO_s_mem());
    s_from_srv = BIO_new(BIO_s_mem());
    SSL_set_bio(srv, s_to_srv, s_from_srv);
    SSL_set_accept_state(srv);

    mbedtls_memory_buffer_alloc_cur_get(&out.peak, &(size_t){0});
    size_t base = out.peak;
    mbedtls_memory_buffer_alloc_max_reset();
    mbedtls_ssl_config conf;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config_init(&conf);
    mbedtls_ssl_init(&ssl);
    CHECK_EQ(net_tls_config(&conf, &s_drbg, &s_ca_roots), 0);
    CHECK_EQ(mbedtls_ssl_setup(&ssl, &conf), 0);
    mbedtls_ssl_set_hostname(&ssl, host);
    mbedtls_ssl_set_bio(&ssl, NULL, bio_send, bio_recv, NULL);

    int r = MBEDTLS_ERR_SSL_WANT_READ;
    for (int i = 0; i < 50 && (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE);
         i++) {
        r = mbedtls_ssl_handshake(&ssl);
        SSL_do_handshake(srv);
    }
    out.result = r;
    out.verify = mbedtls_ssl_get_verify_result(&ssl);
    if (r == 0) {
        snprintf(out.suite, sizeof(out.suite), "%s", mbedtls_ssl_get_ciphersuite(&ssl));
        static const char ask[] = "a1 CAPABILITY\r\n", ans[] = "* CAPABILITY IMAP4rev1\r\n";
        char buf[64] = {0};
        CHECK_EQ(mbedtls_ssl_write(&ssl, (const unsigned char *)ask, sizeof(ask) - 1),
                 (int)sizeof(ask) - 1);
        int n = SSL_read(srv, buf, sizeof(buf) - 1);
        bool in_ok = n == (int)sizeof(ask) - 1 && !memcmp(buf, ask, sizeof(ask) - 1);
        SSL_write(srv, ans, sizeof(ans) - 1);
        memset(buf, 0, sizeof(buf));
        n = mbedtls_ssl_read(&ssl, (unsigned char *)buf, sizeof(buf) - 1);
        out.data_ok = in_ok && n == (int)sizeof(ans) - 1 && !strcmp(buf, ans);
    }
    size_t max_used, max_blocks;
    mbedtls_memory_buffer_alloc_max_get(&max_used, &max_blocks);
    out.peak = max_used - base;
    mbedtls_memory_buffer_alloc_max_reset();
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    SSL_free(srv);
    SSL_CTX_free(sctx);
    return out;
}

/* ---- Tests ----------------------------------------------------------------------------- */

static void test_mozilla_roots(void)
{
    int bad = 0;
    for (int i = 0; i < ca_roots_count; i++) {
        mbedtls_x509_crt c;
        mbedtls_x509_crt_init(&c);
        int r = mbedtls_x509_crt_parse_der(&c, ca_roots_der + ca_roots[i].off, ca_roots[i].len);
        if (r != 0) {
            printf("root %d does not parse (-0x%04x)\n", i, (unsigned)-r);
            bad++;
        } else {
            /* the table's subject is the certificate's (tag and length included) */
            /* the table's subject is mbedTLS's subject_raw (tag and length included), which
             * the CA callback compares with the issuer_raw of the certificate below it */
            CHECK_EQ((long)(ca_roots[i].subj_off - ca_roots[i].off),
                     (long)(c.subject_raw.p - c.raw.p));
            CHECK_EQ((long)ca_roots[i].subj_len, (long)c.subject_raw.len);
        }
        mbedtls_x509_crt_free(&c);
    }
    CHECK(ca_roots_count > 100);
    CHECK_EQ(bad, 0);
}

static void test_handshakes(void)
{
    EVP_PKEY *cak = key(false), *k_ec = key(false), *k_rsa = key(true);
    X509 *ca = cert("Almanac Test Root", cak, NULL, NULL, -86400, 86400L * 3650);
    trust(ca);

    X509 *good = cert("mail.test", k_ec, ca, cak, -3600, 86400L * 90);
    run_t r = handshake(good, k_ec, "mail.test");
    CHECK_EQ(r.result, 0);
    CHECK(r.data_ok);
    CHECK(strstr(r.suite, "ECDHE-ECDSA") != NULL);
    printf("ECDSA: %s, peak %zu bytes\n", r.suite, r.peak);
    size_t peak = r.peak;

    X509 *good_rsa = cert("mail.test", k_rsa, ca, cak, -3600, 86400L * 90);
    r = handshake(good_rsa, k_rsa, "mail.test");
    CHECK_EQ(r.result, 0);
    CHECK(r.data_ok);
    CHECK(strstr(r.suite, "ECDHE-RSA") != NULL);
    printf("RSA: %s, peak %zu bytes\n", r.suite, r.peak);
    peak = r.peak > peak ? r.peak : peak;
    /* The device's pool (radio_net.c POOL_BYTES) holds two connections at once. */
    CHECK(2 * peak < 160u * 1024u);

    r = handshake(good, k_ec, "other.test");
    CHECK_EQ(r.result, MBEDTLS_ERR_X509_CERT_VERIFY_FAILED);
    CHECK_EQ(net_tls_cert_error(r.verify), HAL_NET_E_CERT_NAME);

    X509 *old = cert("mail.test", k_ec, ca, cak, -86400L * 400, -86400L * 10);
    r = handshake(old, k_ec, "mail.test");
    CHECK_EQ(r.result, MBEDTLS_ERR_X509_CERT_VERIFY_FAILED);
    CHECK_EQ(net_tls_cert_error(r.verify), HAL_NET_E_CERT_DATE);

    X509 *future = cert("mail.test", k_ec, ca, cak, 86400L * 10, 86400L * 400);
    r = handshake(future, k_ec, "mail.test");
    CHECK_EQ(net_tls_cert_error(r.verify), HAL_NET_E_CERT_DATE);

    /* Signed by an authority the device does not know. */
    EVP_PKEY *k2 = key(false);
    X509 *ca2 = cert("Somebody Else Root", k2, NULL, NULL, -86400, 86400L * 3650);
    X509 *stranger = cert("mail.test", k_ec, ca2, k2, -3600, 86400L * 90);
    r = handshake(stranger, k_ec, "mail.test");
    CHECK_EQ(r.result, MBEDTLS_ERR_X509_CERT_VERIFY_FAILED);
    CHECK_EQ(net_tls_cert_error(r.verify), HAL_NET_E_CERT);

    /* The RTC never set (1970): every certificate is "not valid yet". */
    time_t real = s_now;
    s_now = 0;
    r = handshake(good, k_ec, "mail.test");
    s_now = real;
    CHECK_EQ(net_tls_cert_error(r.verify), HAL_NET_E_CERT_DATE);

    X509 *all[] = {ca, good, good_rsa, old, future, ca2, stranger};
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        X509_free(all[i]);
    EVP_PKEY_free(cak);
    EVP_PKEY_free(k_ec);
    EVP_PKEY_free(k_rsa);
    EVP_PKEY_free(k2);
}

int main(void)
{
    s_now = time(NULL);
    mbedtls_threading_set_alt(mx_init, mx_free, mx_lock, mx_unlock);
    mbedtls_memory_buffer_alloc_init(s_pool, sizeof(s_pool));
    mbedtls_platform_set_time(fake_time);
    mbedtls_entropy_init(&s_entropy);
    mbedtls_ctr_drbg_init(&s_drbg);
    CHECK_EQ(mbedtls_ctr_drbg_seed(&s_drbg, mbedtls_entropy_func, &s_entropy, NULL, 0), 0);
    test_mozilla_roots();
    test_handshakes();
    TEST_MAIN_END();
}
