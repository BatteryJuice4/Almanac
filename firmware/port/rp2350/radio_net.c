/*
 * radio_net.c — hal_net_* on the device (hal.h "Network connections"; docs/mail.md step 6):
 * TCP over lwIP's raw API, and TLS with mbedTLS on top of it, so a plain connection can
 * switch to TLS at any point (IMAP and SMTP STARTTLS). lwIP's altcp_tls is not used: it
 * starts its handshake only when the connection is made.
 *
 * UNTESTED ON HARDWARE (no board yet). Written against pico-sdk 2.3.1, lwIP 2.2, mbedTLS
 * 3.6 (net/mbedtls_config.h).
 *
 * Threads:
 *   - hal_net_*() (the OS loop, core 0) only touch the connection's buffers, under s_mx,
 *     and wake the net task. They never call lwIP or mbedTLS.
 *   - lwIP's callbacks (its core lock held) copy received bytes into the connection's raw
 *     buffer and wake the net task.
 *   - The "net" task (core 1, with the Wi-Fi task: CLAUDE.md §4) does everything slow: DNS,
 *     connecting, the TLS handshake (a few hundred ms of ECDHE and RSA arithmetic), and
 *     moving bytes between the buffers, mbedTLS and lwIP. It is the only user of mbedTLS.
 *   Lock order: lwIP's core lock (cyw43_arch_lwip_begin(), the same lock the callbacks
 *   hold), then s_mx. The net task never takes the lwIP lock while holding s_mx.
 *
 * Certificates are always checked: the trusted roots are Mozilla's list in flash
 * (assets/gen/ca_roots.c), and mbedTLS's CA callback parses only the root whose subject
 * matches the issuer it is looking for (net_tls.c, tested on the PC by
 * tests/unit/test_tls.c). Dates are checked against the RTC: with the clock
 * never set, every certificate looks "not valid yet" (HAL_NET_E_CERT_DATE), and Mail says
 * to set the clock.
 *
 * Memory: the buffers (20 KB a connection) and mbedTLS's heap (a 320 KB pool, shared
 * with the Terminal's SSH) are in PSRAM; about 1.5 KB of SRAM for the connection table
 * and the task's stack is FreeRTOS heap. Waiting: the task blocks on a task
 * notification; a 500 ms timeout only while a connection is being made (for its time
 * limit). Nothing polls when idle.
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "FreeRTOS.h"
#include "port.h"
#include "rp2350.h"
#include "hal.h"
#include "hardware/psram.h"
#include "lwip/dns.h"
#include "lwip/apps/mdns.h"
#include "lwip/tcp.h"
#include "mbedtls/sha256.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/memory_buffer_alloc.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/ssl.h"
#include "mbedtls/threading.h"
#include "net_tls.h"
#include "os/evt.h"
#include "pico/cyw43_arch.h"
#include "semphr.h"
#include "task.h"

#define TAG "net"

#define NET_STACK_WORDS 2048 /* mbedTLS's handshake uses ~5 KB of stack */
#define RAW_BYTES       8192 /* received from TCP, not yet read (TLS records or plain) */
#define RX_BYTES        8192 /* decrypted, for hal_net_read() */
#define TX_BYTES        4096 /* from hal_net_write(), not yet sent */
#define POOL_BYTES      (320u * 1024u)
#define DNS_MS          15000
#define CONNECT_MS      20000
#define HANDSHAKE_MS    30000
#define CHUNK           1024

typedef struct {
    uint8_t *buf;
    uint32_t cap, head, len;
} ring_t;

enum { C_FREE, C_NEW, C_DNS, C_CONNECTING, C_OPEN, C_DONE };

typedef struct {
    int state;
    int handle;
    bool closing; /* hal_net_close() called; the task frees it */
    uint8_t cert_hash[32]; /* the server certificate's SHA-256 (hal_net_cert) */
    bool cert_have, cert_bad;
    char host[HAL_NET_HOST_MAX + 1];
    uint16_t port;
    unsigned flags;
    struct tcp_pcb *pcb;
    ip_addr_t addr;
    uint32_t deadline; /* ms, for DNS, connecting and the handshake */
    /* Set by lwIP's callbacks (under s_mx). */
    bool dns_ok, dns_failed, tcp_up, remote_eof;
    int tcp_err; /* HAL_NET_E_* once lwIP reported an error (the pcb is gone) */
    /* TLS (the net task's). */
    bool want_tls;  /* hal_net_starttls() asked */
    bool tls_on;    /* the TLS layer is set up (handshake running or done) */
    bool tls_ready; /* handshake done */
    bool tls_from_start;
    bool tls_step; /* a STARTTLS handshake is running: a failure is HAL_NET_EV_TLS */
    bool tls_eof;
    int tls_wlen; /* length of an mbedtls_ssl_write() to repeat after WANT_WRITE */
    mbedtls_ssl_context ssl;
    /* Shared with hal_net_*() (under s_mx). */
    bool announced;   /* HAL_NET_EV_OPEN posted */
    bool data_posted; /* HAL_NET_EV_DATA posted and the buffer not emptied since */
    bool sent_wanted; /* a write was short: post HAL_NET_EV_SENT when there is room */
    bool closed;      /* HAL_NET_EV_CLOSED posted */
    bool accepted;    /* came in on the listening port (HAL_VERSION 7) */
    ring_t raw, rx, tx;
} conn_t;

static conn_t s_conn[HAL_NET_MAX];
static SemaphoreHandle_t s_mx;
static TaskHandle_t s_task;
static int s_gen; /* handle generation */
static bool s_tls_ok;
static mbedtls_ssl_config s_conf;
static mbedtls_entropy_context s_entropy;
static mbedtls_ctr_drbg_context s_drbg;

/* ---- Small helpers --------------------------------------------------------------------- */

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static bool past(uint32_t deadline)
{
    return (int32_t)(now_ms() - deadline) >= 0;
}

static void wake(void)
{
    if (s_task)
        xTaskNotifyGive(s_task);
}

static void lock(void)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(s_mx);
}

static uint32_t ring_room(const ring_t *r)
{
    return r->cap - r->len;
}

static int ring_put(ring_t *r, const uint8_t *p, uint32_t n)
{
    if (n > ring_room(r))
        n = ring_room(r);
    for (uint32_t i = 0; i < n; i++)
        r->buf[(r->head + r->len + i) % r->cap] = p[i];
    r->len += n;
    return (int)n;
}

static int ring_peek(const ring_t *r, uint8_t *p, uint32_t n)
{
    if (n > r->len)
        n = r->len;
    for (uint32_t i = 0; i < n; i++)
        p[i] = r->buf[(r->head + i) % r->cap];
    return (int)n;
}

static void ring_drop(ring_t *r, uint32_t n)
{
    if (n > r->len)
        n = r->len;
    r->head = (r->head + n) % r->cap;
    r->len -= n;
}

static int ring_get(ring_t *r, uint8_t *p, uint32_t n)
{
    int k = ring_peek(r, p, n);
    ring_drop(r, (uint32_t)k);
    return k;
}

/* Under s_mx: the open connection with this handle, or NULL. */
static conn_t *find(int h)
{
    if (h < 0)
        return NULL;
    conn_t *c = &s_conn[h % HAL_NET_MAX];
    return c->state != C_FREE && c->handle == h && !c->closing ? c : NULL;
}

/* The same, also while it is being closed (lwIP's error callback must clear its pcb). */
static conn_t *find_any(int h)
{
    if (h < 0)
        return NULL;
    conn_t *c = &s_conn[h % HAL_NET_MAX];
    return c->state != C_FREE && c->handle == h ? c : NULL;
}

static void post(conn_t *c, int ev, int value)
{
    if (!c->closing)
        evt_post_ctl(EVT_NET, (unsigned)ev | ((unsigned)c->handle << 8), value);
}

/* ---- Buffers in PSRAM ------------------------------------------------------------------- */

static uint8_t __uninitialized_psram("net") s_bufs[HAL_NET_MAX][RAW_BYTES + RX_BYTES + TX_BYTES];
static uint64_t __uninitialized_psram("net") s_pool[POOL_BYTES / 8u];

static bool psram_ok(const void *p, size_t n)
{
    return psram_check_address((void *)p) && psram_check_address((uint8_t *)p + n - 1);
}

/* ---- Certificates ----------------------------------------------------------------------- */

static mbedtls_time_t rtc_time(mbedtls_time_t *t)
{
    mbedtls_time_t now = (mbedtls_time_t)hal_rtc_get();
    if (t)
        *t = now;
    return now;
}

/* mbedTLS's millisecond clock (MBEDTLS_PLATFORM_MS_TIME_ALT). */
mbedtls_ms_time_t mbedtls_ms_time(void)
{
    return (mbedtls_ms_time_t)xTaskGetTickCount() * portTICK_PERIOD_MS;
}

/* mbedTLS's mutexes (MBEDTLS_THREADING_ALT, threading_alt.h): the pool is used by this
 * task (TLS) and by the UI task (the Terminal's SSH, libssh2). */
static void mx_init(mbedtls_threading_mutex_t *m)
{
    m->m = xSemaphoreCreateMutex();
    m->ok = m->m != NULL;
}

static void mx_free(mbedtls_threading_mutex_t *m)
{
    if (m->ok)
        vSemaphoreDelete((SemaphoreHandle_t)m->m);
    m->ok = 0;
}

/* A mutex never set up belongs to an object only one task uses: libssh2 makes its RSA
 * keys without mbedtls_rsa_init(). Only the pool's mutex is really shared. */
static int mx_lock(mbedtls_threading_mutex_t *m)
{
    if (m->ok)
        xSemaphoreTake((SemaphoreHandle_t)m->m, portMAX_DELAY);
    return 0;
}

static int mx_unlock(mbedtls_threading_mutex_t *m)
{
    if (m->ok)
        xSemaphoreGive((SemaphoreHandle_t)m->m);
    return 0;
}

/* The pool, the mutexes and the clock: once, on the first hal_net_open (the caller's
 * task), before any TLS or SSH. */
static bool s_crypto_ok;
static bool crypto_init(void)
{
    if (s_crypto_ok)
        return true;
    if (!psram_ok(s_pool, sizeof(s_pool)))
        return false;
    mbedtls_threading_set_alt(mx_init, mx_free, mx_lock, mx_unlock);
    mbedtls_memory_buffer_alloc_init((unsigned char *)s_pool, sizeof(s_pool));
    mbedtls_platform_set_time(rtc_time);
    s_crypto_ok = true;
    return true;
}

static bool tls_init(void)
{
    if (s_tls_ok)
        return true;
    if (!crypto_init())
        return false;
    mbedtls_entropy_init(&s_entropy);
    mbedtls_ctr_drbg_init(&s_drbg);
    mbedtls_ssl_config_init(&s_conf);
    static const char pers[] = "almanac-net";
    if (mbedtls_ctr_drbg_seed(&s_drbg, mbedtls_entropy_func, &s_entropy,
                              (const unsigned char *)pers, sizeof(pers) - 1) != 0 ||
        net_tls_config(&s_conf, &s_drbg, &net_tls_mozilla) != 0) {
        LOG_W(TAG, "TLS setup failed");
        return false;
    }
    s_tls_ok = true;
    return true;
}

/* ---- mbedTLS's view of the connection ---------------------------------------------------- */

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    conn_t *c = ctx;
    int ret;
    cyw43_arch_lwip_begin();
    if (!c->pcb) {
        ret = MBEDTLS_ERR_SSL_CONN_EOF;
    } else {
        size_t k = tcp_sndbuf(c->pcb);
        if (k > len)
            k = len;
        if (k == 0 || tcp_write(c->pcb, buf, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK) {
            ret = MBEDTLS_ERR_SSL_WANT_WRITE; /* tcp_sent wakes the task */
        } else {
            tcp_output(c->pcb);
            ret = (int)k;
        }
    }
    cyw43_arch_lwip_end();
    return ret;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    conn_t *c = ctx;
    lock();
    int n = ring_get(&c->raw, buf, len > 0xFFFF ? 0xFFFF : (uint32_t)len);
    bool eof = c->remote_eof || c->tcp_err;
    unlock();
    if (n > 0)
        return n;
    return eof ? 0 : MBEDTLS_ERR_SSL_WANT_READ;
}

/* ---- lwIP's callbacks (lwIP's core lock held) ------------------------------------------- */

static int handle_of(void *arg)
{
    return (int)(intptr_t)arg;
}

static void dns_found(const char *name, const ip_addr_t *ip, void *arg)
{
    (void)name;
    lock();
    conn_t *c = find(handle_of(arg));
    if (c && c->state == C_DNS) {
        if (ip) {
            c->addr = *ip;
            c->dns_ok = true;
        } else {
            c->dns_failed = true;
        }
    }
    unlock();
    wake();
}

static err_t on_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)pcb;
    (void)err;
    lock();
    conn_t *c = find(handle_of(arg));
    if (c)
        c->tcp_up = true;
    unlock();
    wake();
    return ERR_OK;
}

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)err;
    lock();
    conn_t *c = find(handle_of(arg));
    if (!c) { /* being closed: the net task closes the pcb */
        unlock();
        if (p) {
            tcp_recved(pcb, p->tot_len);
            pbuf_free(p);
        }
        return ERR_OK;
    }
    if (!p) { /* the server closed its side */
        c->remote_eof = true;
        unlock();
        wake();
        return ERR_OK;
    }
    if (ring_room(&c->raw) < p->tot_len) {
        unlock();
        return ERR_MEM; /* lwIP keeps it and offers it again shortly */
    }
    for (struct pbuf *q = p; q; q = q->next)
        ring_put(&c->raw, q->payload, q->len);
    bool post_data = !c->tls_on && !c->want_tls && c->announced && !c->data_posted;
    if (post_data)
        c->data_posted = true;
    unlock();
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    if (post_data)
        post(c, HAL_NET_EV_DATA, 0);
    wake();
    return ERR_OK;
}

static err_t on_sent(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    (void)arg;
    (void)pcb;
    (void)len;
    wake();
    return ERR_OK;
}

static void on_err(void *arg, err_t err)
{
    lock();
    conn_t *c = find_any(handle_of(arg));
    if (c) {
        c->pcb = NULL; /* lwIP has freed it */
        c->tcp_err = c->state == C_CONNECTING ? HAL_NET_E_CONNECT : HAL_NET_E_CLOSED;
        LOG_I(TAG, "connection %d: lwIP error %d", c->handle, (int)err);
    }
    unlock();
    wake();
}

/* ---- The net task ----------------------------------------------------------------------- */

static void drop_pcb(conn_t *c, bool abort)
{
    cyw43_arch_lwip_begin();
    if (c->pcb) {
        tcp_arg(c->pcb, NULL);
        tcp_recv(c->pcb, NULL);
        tcp_sent(c->pcb, NULL);
        tcp_err(c->pcb, NULL);
        if (abort || tcp_close(c->pcb) != ERR_OK)
            tcp_abort(c->pcb);
        c->pcb = NULL;
    }
    cyw43_arch_lwip_end();
}

static void free_tls(conn_t *c)
{
    if (c->tls_on) {
        mbedtls_ssl_free(&c->ssl);
        lock();
        c->tls_on = c->tls_ready = false;
        unlock();
    }
}

/* Ends a connection with an error: before it was announced as HAL_NET_EV_OPEN (or a
 * STARTTLS as HAL_NET_EV_TLS) with that error, afterwards as HAL_NET_EV_CLOSED. */
static void fail(conn_t *c, int err)
{
    bool tls_step = c->tls_step;
    drop_pcb(c, true);
    free_tls(c);
    lock();
    c->state = C_DONE;
    bool announced = c->announced;
    bool closed = c->closed;
    c->closed = true;
    unlock();
    if (!announced)
        post(c, HAL_NET_EV_OPEN, err);
    else if (tls_step)
        post(c, HAL_NET_EV_TLS, err);
    else if (!closed)
        post(c, HAL_NET_EV_CLOSED, err);
}

static void announce(conn_t *c)
{
    lock();
    c->state = C_OPEN;
    c->announced = true;
    bool data = c->raw.len > 0 && !c->tls_on && !c->data_posted;
    if (data)
        c->data_posted = true;
    unlock();
    post(c, HAL_NET_EV_OPEN, HAL_NET_OK);
    if (data)
        post(c, HAL_NET_EV_DATA, 0);
}

static void start_connect(conn_t *c)
{
    cyw43_arch_lwip_begin();
    c->pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    err_t e = ERR_MEM;
    if (c->pcb) {
        tcp_arg(c->pcb, (void *)(intptr_t)c->handle);
        tcp_recv(c->pcb, on_recv);
        tcp_sent(c->pcb, on_sent);
        tcp_err(c->pcb, on_err);
        e = tcp_connect(c->pcb, &c->addr, c->port, on_connected);
    }
    cyw43_arch_lwip_end();
    if (e != ERR_OK) {
        fail(c, e == ERR_MEM ? HAL_NET_E_MEM : HAL_NET_E_CONNECT);
        return;
    }
    c->state = C_CONNECTING;
    c->deadline = now_ms() + CONNECT_MS;
}

/* Each certificate of the chain, the server's last (depth 0): its hash is kept, and with
 * HAL_NET_TLS_ANY a failed check is only noted (hal_net_cert) instead of ending it. */
static int verify_cb(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    conn_t *c = ctx;
    if (depth == 0 && mbedtls_sha256(crt->raw.p, crt->raw.len, c->cert_hash, 0) == 0)
        c->cert_have = true;
    if (*flags)
        c->cert_bad = true;
    if (c->flags & HAL_NET_TLS_ANY)
        *flags = 0;
    return 0;
}

static void begin_tls(conn_t *c, bool from_start)
{
    c->tls_from_start = from_start;
    c->tls_step = !from_start;
    if (!tls_init()) {
        fail(c, HAL_NET_E_MEM);
        return;
    }
    mbedtls_ssl_init(&c->ssl);
    lock();
    c->tls_on = true;
    unlock();
    c->tls_wlen = 0;
    c->tls_eof = false;
    if (mbedtls_ssl_setup(&c->ssl, &s_conf) != 0 ||
        mbedtls_ssl_set_hostname(&c->ssl, c->host) != 0) {
        fail(c, HAL_NET_E_MEM);
        return;
    }
    mbedtls_ssl_set_bio(&c->ssl, c, bio_send, bio_recv, NULL);
    c->cert_have = c->cert_bad = false;
    mbedtls_ssl_set_verify(&c->ssl, verify_cb, c);
    c->deadline = now_ms() + HANDSHAKE_MS;
}

static void handshake(conn_t *c)
{
    int r = mbedtls_ssl_handshake(&c->ssl);
    if (r == 0) {
        c->tls_ready = true;
        c->tls_step = false;
        LOG_I(TAG, "connection %d: TLS with %s, %s", c->handle, c->host,
              mbedtls_ssl_get_ciphersuite(&c->ssl));
        if (c->tls_from_start)
            announce(c);
        else
            post(c, HAL_NET_EV_TLS, HAL_NET_OK);
        return;
    }
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
        if (past(c->deadline))
            fail(c, HAL_NET_E_TIMEOUT);
        else if (c->tcp_err || c->remote_eof)
            fail(c, HAL_NET_E_TLS);
        return;
    }
    char why[80];
    mbedtls_strerror(r, why, sizeof(why));
    LOG_W(TAG, "connection %d: TLS with %s failed: %s", c->handle, c->host, why);
    fail(c, r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED
                ? net_tls_cert_error(mbedtls_ssl_get_verify_result(&c->ssl))
                : HAL_NET_E_TLS);
}

/* After bytes left the send buffer: tell the app if it was waiting for room. */
static void after_send(conn_t *c)
{
    lock();
    bool tell = c->sent_wanted && ring_room(&c->tx) > 0;
    if (tell)
        c->sent_wanted = false;
    unlock();
    if (tell)
        post(c, HAL_NET_EV_SENT, 0);
}

static void pump_plain(conn_t *c)
{
    uint8_t tmp[CHUNK];
    for (;;) {
        lock();
        int n = ring_peek(&c->tx, tmp, sizeof(tmp));
        unlock();
        if (n == 0)
            break;
        int k = 0;
        cyw43_arch_lwip_begin();
        if (c->pcb) {
            k = tcp_sndbuf(c->pcb);
            k = k > n ? n : k;
            if (k > 0 && tcp_write(c->pcb, tmp, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK)
                k = 0;
            if (k > 0)
                tcp_output(c->pcb);
        }
        cyw43_arch_lwip_end();
        if (k == 0)
            break; /* tcp_sent wakes the task */
        lock();
        ring_drop(&c->tx, (uint32_t)k);
        unlock();
    }
    after_send(c);
}

static void pump_tls(conn_t *c)
{
    uint8_t tmp[CHUNK];
    /* Out. */
    for (;;) {
        lock();
        int n = ring_peek(&c->tx, tmp, c->tls_wlen ? (uint32_t)c->tls_wlen : sizeof(tmp));
        unlock();
        if (n == 0)
            break;
        int r = mbedtls_ssl_write(&c->ssl, tmp, (size_t)n);
        if (r == MBEDTLS_ERR_SSL_WANT_WRITE || r == MBEDTLS_ERR_SSL_WANT_READ) {
            c->tls_wlen = n; /* mbedTLS wants the same call again */
            break;
        }
        c->tls_wlen = 0;
        if (r < 0) {
            fail(c, HAL_NET_E_CLOSED);
            return;
        }
        lock();
        ring_drop(&c->tx, (uint32_t)r);
        unlock();
    }
    after_send(c);
    /* In. */
    bool got = false;
    while (!c->tls_eof) {
        lock();
        uint32_t room = ring_room(&c->rx);
        unlock();
        if (room == 0)
            break; /* hal_net_read() wakes the task when it makes room */
        int r = mbedtls_ssl_read(&c->ssl, tmp, room < sizeof(tmp) ? room : sizeof(tmp));
        if (r > 0) {
            lock();
            ring_put(&c->rx, tmp, (uint32_t)r);
            unlock();
            got = true;
            continue;
        }
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
            break;
        if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_SSL_CONN_EOF) {
            c->tls_eof = true;
            break;
        }
        fail(c, HAL_NET_E_CLOSED);
        return;
    }
    if (got) {
        lock();
        bool p = !c->data_posted;
        c->data_posted = true;
        unlock();
        if (p)
            post(c, HAL_NET_EV_DATA, 0);
    }
}

/* One connection's work. Returns true while it is being made (the task keeps a timeout). */
static bool service(conn_t *c)
{
    if (c->state == C_FREE)
        return false;
    if (c->closing) {
        drop_pcb(c, false);
        free_tls(c);
        lock();
        c->state = C_FREE;
        unlock();
        return false;
    }
    switch (c->state) {
    case C_NEW: {
        if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
            fail(c, HAL_NET_E_NO_NET);
            return false;
        }
        c->state = C_DNS;
        c->deadline = now_ms() + DNS_MS;
        cyw43_arch_lwip_begin();
        err_t e = dns_gethostbyname(c->host, &c->addr, dns_found, (void *)(intptr_t)c->handle);
        cyw43_arch_lwip_end();
        if (e == ERR_OK)
            start_connect(c);
        else if (e != ERR_INPROGRESS)
            fail(c, HAL_NET_E_DNS);
        return true;
    }
    case C_DNS:
        if (c->dns_ok)
            start_connect(c);
        else if (c->dns_failed)
            fail(c, HAL_NET_E_DNS);
        else if (past(c->deadline))
            fail(c, HAL_NET_E_TIMEOUT);
        return true;
    case C_CONNECTING:
        if (c->tcp_err) {
            fail(c, c->tcp_err);
        } else if (c->tcp_up) {
            if (c->flags & HAL_NET_TLS) {
                c->state = C_OPEN; /* announced once the handshake is done */
                begin_tls(c, true);
            } else {
                announce(c);
            }
        } else if (past(c->deadline)) {
            fail(c, HAL_NET_E_TIMEOUT);
        }
        return c->state != C_DONE;
    case C_OPEN:
        if (c->want_tls && !c->tls_on) {
            c->want_tls = false;
            begin_tls(c, false);
        }
        if (c->state != C_OPEN)
            return false;
        if (c->tls_on && !c->tls_ready) {
            handshake(c);
            if (c->state == C_OPEN && c->tls_ready)
                pump_tls(c); /* data that came with the last handshake message */
            return c->state == C_OPEN && !c->tls_ready;
        }
        if (c->tls_ready)
            pump_tls(c);
        else
            pump_plain(c);
        if (c->state != C_OPEN)
            return false;
        /* The end: plain at the TCP FIN, TLS at close_notify or the FIN. */
        bool ended = c->tcp_err || (c->tls_ready ? c->tls_eof : c->remote_eof);
        if (ended && !c->closed) {
            int err = c->tcp_err ? HAL_NET_E_CLOSED : 0;
            lock();
            c->closed = true;
            unlock();
            post(c, HAL_NET_EV_CLOSED, err);
        }
        return false;
    default:
        return false;
    }
}

static void net_task(void *arg)
{
    (void)arg;
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);
        bool busy = false;
        for (int i = 0; i < HAL_NET_MAX; i++)
            busy |= service(&s_conn[i]);
        wait = busy ? pdMS_TO_TICKS(500) : portMAX_DELAY;
    }
}

static bool start(void)
{
    if (s_task)
        return true;
    if (!psram_ok(s_bufs, sizeof(s_bufs))) {
        LOG_W(TAG, "no PSRAM: no network connections");
        return false;
    }
    crypto_init();
    s_mx = xSemaphoreCreateMutex();
    for (int i = 0; i < HAL_NET_MAX; i++) {
        uint8_t *b = s_bufs[i];
        s_conn[i].raw = (ring_t){b, RAW_BYTES, 0, 0};
        s_conn[i].rx = (ring_t){b + RAW_BYTES, RX_BYTES, 0, 0};
        s_conn[i].tx = (ring_t){b + RAW_BYTES + RX_BYTES, TX_BYTES, 0, 0};
    }
    if (!s_mx || xTaskCreate(net_task, "net", NET_STACK_WORDS, NULL, tskIDLE_PRIORITY + 1,
                             &s_task) != pdPASS) {
        LOG_W(TAG, "could not start the net task");
        return false;
    }
    vTaskCoreAffinitySet(s_task, 1u << 1);
    return true;
}

/* ---- hal_net_* ---------------------------------------------------------------------------- */

/* Under s_mx: a free connection, cleared, with a new handle; NULL if none. */
static conn_t *new_slot(void)
{
    int slot = -1;
    for (int i = 0; i < HAL_NET_MAX && slot < 0; i++)
        if (s_conn[i].state == C_FREE)
            slot = i;
    if (slot < 0)
        return NULL;
    conn_t *c = &s_conn[slot];
    ring_t raw = c->raw, rx = c->rx, tx = c->tx;
    memset(c, 0, offsetof(conn_t, raw));
    c->raw = (ring_t){raw.buf, raw.cap, 0, 0};
    c->rx = (ring_t){rx.buf, rx.cap, 0, 0};
    c->tx = (ring_t){tx.buf, tx.cap, 0, 0};
    s_gen = (s_gen + 1) % (HAL_NET_HANDLES / HAL_NET_MAX);
    c->handle = slot + HAL_NET_MAX * s_gen;
    return c;
}

int hal_net_open(const char *host, uint16_t port, unsigned flags)
{
    if (hal_wifi_state() != HAL_WIFI_CONNECTED)
        return HAL_NET_E_NO_NET;
    if (!host || !host[0] || strlen(host) > HAL_NET_HOST_MAX)
        return HAL_NET_E_DNS;
    if (!start())
        return HAL_NET_E_MEM;
    lock();
    conn_t *c = new_slot();
    if (!c) {
        unlock();
        return HAL_NET_E_BUSY;
    }
    snprintf(c->host, sizeof(c->host), "%s", host);
    c->port = port;
    c->flags = flags;
    c->state = C_NEW;
    int h = c->handle;
    unlock();
    wake();
    return h;
}

int hal_net_starttls(int h)
{
    lock();
    conn_t *c = find(h);
    int rc = HAL_NET_E_CLOSED;
    if (c && c->state == C_OPEN && !c->tls_on && !c->want_tls && !c->closed) {
        c->want_tls = true;
        c->data_posted = false;
        rc = HAL_NET_OK;
    }
    unlock();
    if (rc == HAL_NET_OK)
        wake();
    return rc;
}

int hal_net_write(int h, const void *data, int len)
{
    lock();
    conn_t *c = find(h);
    int rc;
    if (!c || c->state != C_OPEN || c->closed) {
        rc = HAL_NET_E_CLOSED;
    } else {
        rc = ring_put(&c->tx, data, len > 0 ? (uint32_t)len : 0);
        if (rc < len)
            c->sent_wanted = true;
    }
    unlock();
    if (rc > 0)
        wake();
    return rc;
}

int hal_net_cert(int h, uint8_t hash[32], bool *trusted)
{
    lock();
    conn_t *c = find(h);
    int r = !c ? HAL_NET_E_CLOSED : !c->tls_ready || !c->cert_have ? HAL_NET_E_TLS : HAL_NET_OK;
    if (r == HAL_NET_OK) {
        memcpy(hash, c->cert_hash, 32);
        *trusted = !c->cert_bad;
    }
    unlock();
    return r;
}

int hal_net_read(int h, void *buf, int cap)
{
    lock();
    conn_t *c = find(h);
    int rc;
    if (!c) {
        rc = HAL_NET_E_CLOSED;
    } else {
        ring_t *r = c->tls_on || c->want_tls ? &c->rx : &c->raw;
        rc = ring_get(r, buf, cap > 0 ? (uint32_t)cap : 0);
        if (r->len == 0) {
            c->data_posted = false;
            if (rc == 0 && (c->closed || c->state == C_DONE))
                rc = HAL_NET_E_CLOSED;
        }
    }
    unlock();
    if (rc > 0)
        wake(); /* room again: the task may decrypt more, or lwIP offer refused data */
    return rc;
}

void hal_net_close(int h)
{
    lock();
    conn_t *c = find(h);
    if (c)
        c->closing = true;
    unlock();
    if (c)
        wake();
}

/* Wi-Fi is going down (radio_wifi.c, before the interface goes): every connection ends. */
void net_pico_wifi_down(void)
{
    if (!s_task)
        return;
    lock();
    for (int i = 0; i < HAL_NET_MAX; i++)
        if (s_conn[i].state != C_FREE && !s_conn[i].closing && s_conn[i].tcp_err == 0)
            s_conn[i].tcp_err = HAL_NET_E_NO_NET;
    unlock();
    wake();
}

/* ---- Listening and mDNS (HAL_VERSION 7; Wi-Fi sync, os/linknet.c) ---------------------- */

static struct tcp_pcb *s_listen;
static bool s_mdns_init, s_mdns_on;

/* lwIP's core lock held: a computer connected. It takes a free connection, already open. */
static err_t on_accept(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK || !pcb)
        return ERR_VAL;
    lock();
    conn_t *c = new_slot();
    if (!c) {
        unlock();
        tcp_abort(pcb);
        return ERR_ABRT; /* busy: refused */
    }
    c->pcb = pcb;
    c->state = C_OPEN;
    c->announced = true; /* HAL_NET_EV_ACCEPT, not OPEN */
    c->accepted = true;
    c->tcp_up = true;
    snprintf(c->host, sizeof(c->host), "%s", ipaddr_ntoa(&pcb->remote_ip));
    int h = c->handle;
    unlock();
    tcp_arg(pcb, (void *)(intptr_t)h);
    tcp_recv(pcb, on_recv);
    tcp_sent(pcb, on_sent);
    tcp_err(pcb, on_err);
    evt_post_ctl(EVT_NET, (unsigned)HAL_NET_EV_ACCEPT | ((unsigned)h << 8), 0);
    wake();
    return ERR_OK;
}

int hal_net_listen(uint16_t port)
{
    if (hal_wifi_state() != HAL_WIFI_CONNECTED)
        return HAL_NET_E_NO_NET;
    if (!start())
        return HAL_NET_E_MEM;
    hal_net_unlisten();
    cyw43_arch_lwip_begin();
    struct tcp_pcb *p = tcp_new_ip_type(IPADDR_TYPE_V4);
    err_t e = p ? tcp_bind(p, IP_ANY_TYPE, port) : ERR_MEM;
    if (e == ERR_OK) {
        s_listen = tcp_listen_with_backlog(p, 1);
        if (s_listen) {
            tcp_accept(s_listen, on_accept);
        } else {
            tcp_close(p);
            e = ERR_MEM;
        }
    } else if (p) {
        tcp_close(p);
    }
    cyw43_arch_lwip_end();
    return e == ERR_OK ? HAL_NET_OK : HAL_NET_E_MEM;
}

void hal_net_unlisten(void)
{
    cyw43_arch_lwip_begin();
    if (s_listen) {
        tcp_accept(s_listen, NULL);
        tcp_close(s_listen);
        s_listen = NULL;
    }
    cyw43_arch_lwip_end();
}

bool hal_net_peer(int h, char *out, int cap)
{
    lock();
    conn_t *c = find(h);
    bool ok = c && c->accepted;
    if (ok)
        snprintf(out, (size_t)cap, "%s", c->host);
    unlock();
    return ok;
}

static char s_txt[64];
static int s_txt_len;

static void mdns_txt(struct mdns_service *service, void *userdata)
{
    (void)userdata;
    for (int i = 0; i < s_txt_len && s_txt[i];) { /* NUL-separated items, an empty one ends */
        int n = (int)strlen(s_txt + i);
        mdns_resp_add_service_txtitem(service, s_txt + i, (u8_t)n);
        i += n + 1;
    }
}

void hal_net_advertise(const char *name, const char *service, uint16_t port, const char *txt)
{
    struct netif *nif = &cyw43_state.netif[CYW43_ITF_STA];
    cyw43_arch_lwip_begin();
    if (s_mdns_on) {
        mdns_resp_remove_netif(nif);
        s_mdns_on = false;
    }
    if (name && service) {
        if (!s_mdns_init) {
            mdns_resp_init();
            s_mdns_init = true;
        }
        s_txt_len = 0;
        for (const char *t = txt; t && *t && s_txt_len + (int)strlen(t) + 2 < (int)sizeof(s_txt);
             t += strlen(t) + 1) {
            memcpy(s_txt + s_txt_len, t, strlen(t) + 1);
            s_txt_len += (int)strlen(t) + 1;
        }
        s_txt[s_txt_len] = '\0';
        /* "_almanac-link._tcp": lwIP wants "_almanac-link" and the protocol apart */
        char svc[32];
        snprintf(svc, sizeof(svc), "%s", service);
        char *dot = strstr(svc, "._tcp");
        if (dot)
            *dot = '\0';
        char host[32]; /* a host name from the device's: letters, digits and dashes */
        int n = 0;
        for (const char *c = name; *c && n < (int)sizeof(host) - 1; c++)
            host[n++] = (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') ? *c
                        : (*c >= 'A' && *c <= 'Z')                           ? (char)(*c + 32)
                                                                             : '-';
        host[n] = '\0';
        if (mdns_resp_add_netif(nif, n ? host : "almanac") == ERR_OK) {
            s_mdns_on = true;
            if (mdns_resp_add_service(nif, name, svc, DNSSD_PROTO_TCP, port, mdns_txt, NULL) < 0)
                LOG_W(TAG, "mDNS: the service was not added");
        } else {
            LOG_W(TAG, "mDNS: could not start");
        }
    }
    cyw43_arch_lwip_end();
}

