/*
 * mbedtls_config.h — mbedTLS 3.6 for the device's TLS client (port/rp2350/radio_net.c; the
 * SDK's pico_mbedtls includes it through pico_mbedtls_config.h).
 *
 * TLS 1.2, client only, certificates always checked (roots found through
 * MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK). Key exchange ECDHE (RSA or ECDSA
 * certificates) with AES-GCM or ChaCha20-Poly1305: what mail providers offer, and nothing
 * weaker. Memory comes from a pool in PSRAM (MBEDTLS_MEMORY_BUFFER_ALLOC_C), locked with
 * mutexes because the Terminal's SSH (libssh2, the UI task) uses mbedTLS too. Randomness:
 * the RP2350's TRNG (pico_mbedtls.c's mbedtls_hardware_poll). Time: the RTC
 * (mbedtls_platform_set_time()), to check certificates' dates.
 *
 * TLS 1.3 would need the PSA crypto layer; left for later (every provider in
 * docs/mail.md still offers 1.2). UNTESTED ON HARDWARE.
 */
#ifndef PDA_MBEDTLS_CONFIG_H
#define PDA_MBEDTLS_CONFIG_H

/* System */
#define MBEDTLS_HAVE_ASM
#define MBEDTLS_HAVE_TIME
#define MBEDTLS_HAVE_TIME_DATE
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_TIME_ALT
#define MBEDTLS_PLATFORM_MS_TIME_ALT /* mbedtls_ms_time() in port/rp2350/radio_net.c */
#define MBEDTLS_MEMORY_BUFFER_ALLOC_C
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT
#define MBEDTLS_DEPRECATED_REMOVED
#define MBEDTLS_ERROR_C
#define MBEDTLS_THREADING_C   /* the pool is shared by the net and UI tasks (SSH) */
#define MBEDTLS_THREADING_ALT /* threading_alt.h */

/* Randomness */
#define MBEDTLS_ENTROPY_C
#define MBEDTLS_CTR_DRBG_C

/* Hashes and ciphers */
#define MBEDTLS_MD_C
#define MBEDTLS_SHA1_C   /* old certificate chains still sign with it */
#define MBEDTLS_SHA224_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_SHA384_C
#define MBEDTLS_SHA512_C
#define MBEDTLS_AES_C
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_AES_FEWER_TABLES
#define MBEDTLS_GCM_C
#define MBEDTLS_CHACHA20_C
#define MBEDTLS_POLY1305_C
#define MBEDTLS_CHACHAPOLY_C
#define MBEDTLS_CIPHER_C
#define MBEDTLS_CIPHER_MODE_CTR /* SSH: aes-ctr (libssh2) */

/* Public keys */
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_RSA_C
#define MBEDTLS_PKCS1_V15
#define MBEDTLS_PKCS1_V21
#define MBEDTLS_ECP_C
#define MBEDTLS_ECDH_C
#define MBEDTLS_ECDSA_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C
#define MBEDTLS_OID_C
#define MBEDTLS_PK_C
#define MBEDTLS_PK_PARSE_C
#define MBEDTLS_PEM_PARSE_C /* SSH keys (libssh2) */
#define MBEDTLS_BASE64_C
#define MBEDTLS_PK_WRITE_C  /* SSH keys made on the device (term_ssh.c) */
#define MBEDTLS_PEM_WRITE_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_DP_SECP384R1_ENABLED
#define MBEDTLS_ECP_DP_SECP521R1_ENABLED
#define MBEDTLS_ECP_DP_CURVE25519_ENABLED
#define MBEDTLS_ECP_NIST_OPTIM

/* Certificates */
#define MBEDTLS_X509_USE_C
#define MBEDTLS_X509_CRT_PARSE_C
#define MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK

/* TLS */
#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_CLI_C
#define MBEDTLS_SSL_PROTO_TLS1_2
#define MBEDTLS_SSL_SERVER_NAME_INDICATION
#define MBEDTLS_SSL_ENCRYPT_THEN_MAC
#define MBEDTLS_SSL_EXTENDED_MASTER_SECRET
#define MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED
#define MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA_ENABLED
#define MBEDTLS_SSL_IN_CONTENT_LEN  16384 /* a server may send full-size records */
#define MBEDTLS_SSL_OUT_CONTENT_LEN 4096  /* ours are small */

/* The PC test (tests/unit/test_tls.c) measures how much of the pool a connection takes. */
#ifdef PDA_TLS_HOST_TEST
#define MBEDTLS_MEMORY_DEBUG
#endif

#endif /* PDA_MBEDTLS_CONFIG_H */
