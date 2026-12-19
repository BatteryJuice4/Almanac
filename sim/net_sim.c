/*
 * net_sim.c — the simulator's hal_net_* (net_sim.h).
 *
 * Fake connections (the fake mail server) run on the caller's thread: what the device
 * writes goes straight to the server, whose answer is buffered and announced with
 * EVT_NET. Real connections (PDA_SIM_REAL_NET) each get a thread that connects, does the
 * TLS handshake with OpenSSL (the system's trusted roots, the host name checked), and then
 * moves bytes between the socket and the connection's buffers.
 */
#include "net_sim.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "linkpc_fake.h"
#include "mail_fake.h"
#include "irc_fake.h"
#include "telnet_fake.h"
#include "weather_fake.h"
#include "web_fake.h"
#include "os/evt.h"

#ifdef PDA_SIM_REAL_NET
#include <errno.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <openssl/err.h>
#include <openssl/opensslv.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif

#define BUF_SIZE (64 * 1024)

typedef struct {
    bool used, fake;
    bool telnet; /* with fake: the Telnet server (telnet_fake.c), not the mail one */
    bool irc;    /* with fake: the IRC server (irc_fake.c) */
    bool weather; /* with fake: a forecast server (weather_fake.c) */
    bool web;     /* with fake: a web server or Gemini capsule (web_fake.c) */
    bool pc;      /* with fake: the fake computer syncing over Wi-Fi (linkpc_fake.c) */
    bool accepted; /* came in on the listening port (real: no connecting) */
    char peer[48]; /* hal_net_peer */
    bool tls_any; /* HAL_NET_TLS_ANY */
    uint8_t cert[32]; /* hal_net_cert */
    bool cert_have, cert_trusted;
    int handle; /* slot + HAL_NET_MAX * a generation count: stale events are told apart */
    bool ended; /* closed by the far end or an error */
    int end_err;
    bool rx_posted, tx_was_full;
    /* fake servers: what did not fit in rx yet (a big page), moved in as the device reads;
       their close waits until it has all been read */
    uint8_t *pend;
    int pend_len, pend_cap;
    bool close_waits;
    int close_err;
    uint8_t rx[BUF_SIZE];
    int rx_len;
#ifdef PDA_SIM_REAL_NET
    uint8_t tx[BUF_SIZE];
    int tx_len;
    pthread_t th;
    bool th_running;
    int wake[2]; /* pipe: the device wrote, wants TLS, or closed */
    bool want_close, want_tls;
    bool tls_start; /* HAL_NET_TLS: handshake first */
    char host[HAL_NET_HOST_MAX + 1];
    uint16_t port;
    int fd;
    SSL *ssl;
#endif
} conn_t;

static conn_t s_conn[HAL_NET_MAX];
static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;

static void post(int h, int ev, int value)
{
    evt_post_ctl(EVT_NET, (unsigned)(ev | (h << 8)), value);
    hal_signal_event();
}

static int s_gen;

static conn_t *conn(int h)
{
    if (h < 0 || h >= HAL_NET_HANDLES)
        return NULL;
    conn_t *c = &s_conn[h % HAL_NET_MAX];
    return c->used && c->handle == h ? c : NULL;
}

/* Adds received bytes (taking at most what fits); announces them once. Lock held. */
static int rx_add(int h, conn_t *c, const void *data, int len)
{
    int room = BUF_SIZE - c->rx_len;
    if (len > room)
        len = room;
    memcpy(c->rx + c->rx_len, data, (size_t)len);
    c->rx_len += len;
    if (len > 0 && !c->rx_posted) {
        c->rx_posted = true;
        post(h, HAL_NET_EV_DATA, 0);
    }
    return len;
}

void net_sim_deliver(int h, const void *data, int len)
{
    pthread_mutex_lock(&s_mu);
    conn_t *c = conn(h);
    if (c && !c->ended) {
        int took = c->pend_len ? 0 : rx_add(h, c, data, len);
        if (took < len) { /* the rest waits for the device to read */
            int need = c->pend_len + (len - took);
            if (need > c->pend_cap) {
                int cap = need * 2;
                uint8_t *p = realloc(c->pend, (size_t)cap);
                if (!p) {
                    fprintf(stderr, "net_sim: connection %d: no memory for its data\n", h);
                    pthread_mutex_unlock(&s_mu);
                    return;
                }
                c->pend = p;
                c->pend_cap = cap;
            }
            memcpy(c->pend + c->pend_len, (const uint8_t *)data + took, (size_t)(len - took));
            c->pend_len = need;
        }
    }
    pthread_mutex_unlock(&s_mu);
}

void net_sim_closed(int h, int err)
{
    pthread_mutex_lock(&s_mu);
    conn_t *c = conn(h);
    if (c && !c->ended && c->pend_len > 0) {
        c->close_waits = true; /* after the data still waiting */
        c->close_err = err;
    } else if (c && !c->ended) {
        c->ended = true;
        c->end_err = err;
        post(h, HAL_NET_EV_CLOSED, err);
    }
    pthread_mutex_unlock(&s_mu);
}

/* ---- Real connections ------------------------------------------------------------------- */

#ifdef PDA_SIM_REAL_NET

static SSL_CTX *s_ctx;

static int tls_error(SSL *ssl)
{
    long v = SSL_get_verify_result(ssl);
    switch (v) {
    case X509_V_OK:
        return HAL_NET_E_TLS;
    case X509_V_ERR_HOSTNAME_MISMATCH:
        return HAL_NET_E_CERT_NAME;
    case X509_V_ERR_CERT_HAS_EXPIRED:
    case X509_V_ERR_CERT_NOT_YET_VALID:
        return HAL_NET_E_CERT_DATE;
    default:
        return HAL_NET_E_CERT;
    }
}

/* The handshake on the connected socket (blocking, with the socket's timeouts). */
static int tls_handshake(conn_t *c)
{
    if (!s_ctx) {
        s_ctx = SSL_CTX_new(TLS_client_method());
        if (!s_ctx)
            return HAL_NET_E_MEM;
        SSL_CTX_set_min_proto_version(s_ctx, TLS1_2_VERSION);
        SSL_CTX_set_default_verify_paths(s_ctx);
        SSL_CTX_set_verify(s_ctx, SSL_VERIFY_PEER, NULL);
    }
    c->ssl = SSL_new(s_ctx);
    if (!c->ssl)
        return HAL_NET_E_MEM;
    SSL_set_tlsext_host_name(c->ssl, c->host);
    if (c->tls_any)
        SSL_set_verify(c->ssl, SSL_VERIFY_NONE, NULL); /* checked by its hash instead */
#if OPENSSL_VERSION_MAJOR >= 4
    int named = SSL_set1_dnsname(c->ssl, c->host); /* the certificate must name the host */
#else
    int named = SSL_set1_host(c->ssl, c->host);
#endif
    if (named != 1) {
        SSL_free(c->ssl);
        c->ssl = NULL;
        return HAL_NET_E_MEM;
    }
    SSL_set_fd(c->ssl, c->fd);
    int fl = fcntl(c->fd, F_GETFL, 0);
    fcntl(c->fd, F_SETFL, fl & ~O_NONBLOCK);
    int rc = SSL_connect(c->ssl);
    fcntl(c->fd, F_SETFL, fl | O_NONBLOCK);
    if (rc != 1) {
        int e = tls_error(c->ssl);
        SSL_free(c->ssl);
        c->ssl = NULL;
        return e;
    }
#if OPENSSL_VERSION_MAJOR >= 3
    X509 *peer = SSL_get1_peer_certificate(c->ssl);
#else
    X509 *peer = SSL_get_peer_certificate(c->ssl);
#endif
    unsigned dn = 0;
    if (peer && X509_digest(peer, EVP_sha256(), c->cert, &dn) == 1 && dn == 32) {
        c->cert_have = true;
        c->cert_trusted = SSL_get_verify_result(c->ssl) == X509_V_OK;
    }
    X509_free(peer);
    return HAL_NET_OK;
}

static int tcp_connect(conn_t *c)
{
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    char port[8];
    snprintf(port, sizeof(port), "%u", c->port);
    if (getaddrinfo(c->host, port, &hints, &res) != 0 || !res)
        return HAL_NET_E_DNS;
    int err = HAL_NET_E_CONNECT;
    for (struct addrinfo *a = res; a; a = a->ai_next) {
        int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0)
            continue;
        struct timeval tv = {15, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) {
            c->fd = fd;
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
            err = HAL_NET_OK;
            break;
        }
        err = (errno == EAGAIN || errno == EINPROGRESS || errno == ETIMEDOUT) ? HAL_NET_E_TIMEOUT
                                                                              : HAL_NET_E_CONNECT;
        close(fd);
    }
    freeaddrinfo(res);
    return err;
}

static void end(int h, conn_t *c, int err)
{
    pthread_mutex_lock(&s_mu);
    if (!c->ended) {
        c->ended = true;
        c->end_err = err;
        if (!c->want_close)
            post(h, HAL_NET_EV_CLOSED, err);
    }
    pthread_mutex_unlock(&s_mu);
}

static void *conn_thread(void *arg)
{
    int h = (int)(intptr_t)arg;
    conn_t *c = &s_conn[h % HAL_NET_MAX];
    int rc = c->accepted ? HAL_NET_OK : tcp_connect(c);
    if (rc == HAL_NET_OK && c->tls_start)
        rc = tls_handshake(c);
    pthread_mutex_lock(&s_mu);
    bool closing = c->want_close;
    if (!closing)
        post(h, c->accepted ? HAL_NET_EV_ACCEPT : HAL_NET_EV_OPEN, rc);
    if (rc != HAL_NET_OK)
        c->ended = true;
    pthread_mutex_unlock(&s_mu);
    if (rc != HAL_NET_OK || closing)
        return NULL;

    uint8_t buf[16384];
    for (;;) {
        pthread_mutex_lock(&s_mu);
        bool want_close = c->want_close, want_tls = c->want_tls && c->tx_len == 0;
        bool want_out = c->tx_len > 0, room = c->rx_len < BUF_SIZE;
        pthread_mutex_unlock(&s_mu);
        if (want_close)
            break;
        if (want_tls) {
            int t = tls_handshake(c);
            pthread_mutex_lock(&s_mu);
            c->want_tls = false;
            post(h, HAL_NET_EV_TLS, t);
            pthread_mutex_unlock(&s_mu);
            if (t != HAL_NET_OK) {
                end(h, c, t);
                break;
            }
            continue;
        }
        bool pending = c->ssl && SSL_pending(c->ssl) > 0;
        struct pollfd pf[2] = {{c->fd, (short)((room ? POLLIN : 0) | (want_out ? POLLOUT : 0)), 0},
                               {c->wake[0], POLLIN, 0}};
        if (!pending && poll(pf, 2, -1) < 0 && errno != EINTR)
            break;
        if (pf[1].revents & POLLIN) {
            char d[64];
            while (read(c->wake[0], d, sizeof(d)) > 0) {
            }
        }
        if (room && (pending || (pf[0].revents & (POLLIN | POLLHUP | POLLERR)))) {
            int n;
            pthread_mutex_lock(&s_mu);
            int cap = BUF_SIZE - c->rx_len;
            pthread_mutex_unlock(&s_mu);
            if (cap > (int)sizeof(buf))
                cap = (int)sizeof(buf);
            if (c->ssl) {
                n = SSL_read(c->ssl, buf, cap);
                if (n <= 0) {
                    int e = SSL_get_error(c->ssl, n);
                    if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE)
                        n = -2;
                    else if (e == SSL_ERROR_ZERO_RETURN)
                        n = 0;
                    else
                        n = -1;
                }
            } else {
                n = (int)recv(c->fd, buf, (size_t)cap, 0);
                if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                    n = -2;
            }
            if (n > 0) {
                pthread_mutex_lock(&s_mu);
                rx_add(h, c, buf, n);
                pthread_mutex_unlock(&s_mu);
            } else if (n == 0 || n == -1) {
                end(h, c, n == 0 ? 0 : HAL_NET_E_CLOSED);
                break;
            }
        }
        if (want_out && (pf[0].revents & POLLOUT)) {
            pthread_mutex_lock(&s_mu);
            int len = c->tx_len < (int)sizeof(buf) ? c->tx_len : (int)sizeof(buf);
            memcpy(buf, c->tx, (size_t)len);
            pthread_mutex_unlock(&s_mu);
            int n;
            if (c->ssl) {
                n = SSL_write(c->ssl, buf, len);
                if (n <= 0) {
                    int e = SSL_get_error(c->ssl, n);
                    n = (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) ? 0 : -1;
                }
            } else {
                n = (int)send(c->fd, buf, (size_t)len, MSG_NOSIGNAL);
                if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                    n = 0;
            }
            if (n < 0) {
                end(h, c, HAL_NET_E_CLOSED);
                break;
            }
            pthread_mutex_lock(&s_mu);
            memmove(c->tx, c->tx + n, (size_t)(c->tx_len - n));
            c->tx_len -= n;
            if (n > 0 && c->tx_was_full) {
                c->tx_was_full = false;
                post(h, HAL_NET_EV_SENT, 0);
            }
            pthread_mutex_unlock(&s_mu);
        }
    }
    return NULL;
}

static void real_free(conn_t *c)
{
    if (c->th_running) {
        pthread_mutex_lock(&s_mu);
        c->want_close = true;
        pthread_mutex_unlock(&s_mu);
        if (write(c->wake[1], "x", 1) < 0) {
            /* the thread checks want_close anyway */
        }
        pthread_join(c->th, NULL);
        c->th_running = false;
    }
    if (c->ssl) {
        SSL_shutdown(c->ssl);
        SSL_free(c->ssl);
        c->ssl = NULL;
    }
    if (c->fd >= 0)
        close(c->fd);
    c->fd = -1;
    if (c->wake[0] >= 0) {
        close(c->wake[0]);
        close(c->wake[1]);
    }
    c->wake[0] = c->wake[1] = -1;
}

static void wake_thread(conn_t *c)
{
    if (write(c->wake[1], "x", 1) < 0) {
        /* full pipe: the thread is already due to look */
    }
}

#endif /* PDA_SIM_REAL_NET */

/* ---- hal_net_* -------------------------------------------------------------------------- */

/* A free connection, cleared and given a new handle; -1 if none. */
static int new_conn(void)
{
    int slot = -1;
    pthread_mutex_lock(&s_mu);
    for (int i = 0; i < HAL_NET_MAX; i++)
        if (!s_conn[i].used) {
            slot = i;
            break;
        }
    if (slot < 0) {
        pthread_mutex_unlock(&s_mu);
        return -1;
    }
    conn_t *c = &s_conn[slot];
    free(c->pend);
    memset(c, 0, offsetof(conn_t, rx));
    s_gen = (s_gen + 1) % (HAL_NET_HANDLES / HAL_NET_MAX);
    int h = slot + HAL_NET_MAX * s_gen;
    c->handle = h;
    c->used = true;
    c->rx_len = 0;
#ifdef PDA_SIM_REAL_NET
    c->fd = -1;
    c->wake[0] = c->wake[1] = -1;
#endif
    pthread_mutex_unlock(&s_mu);
    return h;
}

int hal_net_open(const char *host, uint16_t port, unsigned flags)
{
    if (hal_wifi_state() != HAL_WIFI_CONNECTED)
        return HAL_NET_E_NO_NET;
    if (!host || !*host || strlen(host) > HAL_NET_HOST_MAX)
        return HAL_NET_E_DNS;
    int h = new_conn();
    if (h < 0)
        return HAL_NET_E_BUSY;
    conn_t *c = &s_conn[h % HAL_NET_MAX];

    c->telnet = c->weather = c->web = c->irc = false;
    c->tls_any = (flags & HAL_NET_TLS_ANY) != 0;
    if (irc_fake_match(host, port)) {
        c->fake = c->irc = true;
        int rc = irc_fake_connect(h, port, flags, c->cert, &c->cert_trusted);
        c->cert_have = rc == HAL_NET_OK && (flags & HAL_NET_TLS);
        if (rc != HAL_NET_OK)
            c->ended = true;
        post(h, HAL_NET_EV_OPEN, rc);
        return h;
    }
    if (web_fake_match(host, port)) {
        c->fake = c->web = true;
        int rc = web_fake_connect(h, host, port, flags, c->cert, &c->cert_trusted);
        c->cert_have = rc == HAL_NET_OK && (flags & HAL_NET_TLS);
        if (rc != HAL_NET_OK)
            c->ended = true;
        post(h, HAL_NET_EV_OPEN, rc);
        return h;
    }
    if (weather_fake_match(host, port)) {
        c->fake = c->weather = true;
        int rc = weather_fake_connect(h, host);
        if (rc != HAL_NET_OK)
            c->ended = true;
        post(h, HAL_NET_EV_OPEN, rc);
        return h;
    }
    if (telnet_fake_match(host, port)) {
        c->fake = c->telnet = true;
        post(h, HAL_NET_EV_OPEN, HAL_NET_OK); /* then its greeting, as a real one */
        telnet_fake_connect(h);
        return h;
    }
    if (mail_fake_enabled()) {
        c->fake = true;
        int rc = mail_fake_connect(h, host, port, flags);
        if (rc != HAL_NET_OK)
            c->ended = true;
        post(h, HAL_NET_EV_OPEN, rc);
        return h;
    }
#ifdef PDA_SIM_REAL_NET
    c->tx_len = 0;
    c->want_close = c->want_tls = false;
    c->tls_start = (flags & HAL_NET_TLS) != 0;
    snprintf(c->host, sizeof(c->host), "%s", host);
    c->port = port;
    c->fd = -1;
    c->ssl = NULL;
    if (pipe(c->wake) != 0) {
        c->used = false;
        return HAL_NET_E_MEM;
    }
    fcntl(c->wake[0], F_SETFL, O_NONBLOCK);
    fcntl(c->wake[1], F_SETFL, O_NONBLOCK);
    if (pthread_create(&c->th, NULL, conn_thread, (void *)(intptr_t)h) != 0) {
        close(c->wake[0]);
        close(c->wake[1]);
        c->used = false;
        return HAL_NET_E_MEM;
    }
    c->th_running = true;
    return h;
#else
    c->ended = true;
    post(h, HAL_NET_EV_OPEN, HAL_NET_E_CONNECT);
    return h;
#endif
}

int hal_net_starttls(int h)
{
    conn_t *c = conn(h);
    if (!c || c->ended)
        return HAL_NET_E_CLOSED;
    if (c->fake) {
        post(h, HAL_NET_EV_TLS, mail_fake_starttls(h));
        return HAL_NET_OK;
    }
#ifdef PDA_SIM_REAL_NET
    pthread_mutex_lock(&s_mu);
    c->want_tls = true;
    pthread_mutex_unlock(&s_mu);
    wake_thread(c);
#endif
    return HAL_NET_OK;
}

int hal_net_write(int h, const void *data, int len)
{
    conn_t *c = conn(h);
    if (!c || c->ended)
        return HAL_NET_E_CLOSED;
    if (len <= 0)
        return 0;
    if (c->fake) {
        if (c->web)
            web_fake_recv(h, data, len);
        else if (c->weather)
            weather_fake_recv(h, data, len);
        else if (c->telnet)
            telnet_fake_recv(h, data, len);
        else if (c->irc)
            irc_fake_recv(h, data, len);
        else if (c->pc)
            linkpc_fake_recv(h, data, len);
        else
            mail_fake_recv(h, data, len);
        return len;
    }
#ifdef PDA_SIM_REAL_NET
    pthread_mutex_lock(&s_mu);
    int room = BUF_SIZE - c->tx_len;
    int n = len < room ? len : room;
    memcpy(c->tx + c->tx_len, data, (size_t)n);
    c->tx_len += n;
    if (n < len)
        c->tx_was_full = true;
    pthread_mutex_unlock(&s_mu);
    wake_thread(c);
    return n;
#else
    return HAL_NET_E_CLOSED;
#endif
}

int hal_net_read(int h, void *buf, int cap)
{
    pthread_mutex_lock(&s_mu);
    conn_t *c = conn(h);
    if (!c) {
        pthread_mutex_unlock(&s_mu);
        return HAL_NET_E_CLOSED;
    }
    int n = c->rx_len < cap ? c->rx_len : cap;
    memcpy(buf, c->rx, (size_t)n);
    memmove(c->rx, c->rx + n, (size_t)(c->rx_len - n));
    c->rx_len -= n;
    if (c->rx_len == 0)
        c->rx_posted = false;
    if (c->pend_len > 0) { /* a fake server's waiting data, as much as now fits */
        int took = rx_add(h, c, c->pend, c->pend_len);
        memmove(c->pend, c->pend + took, (size_t)(c->pend_len - took));
        c->pend_len -= took;
        if (c->pend_len == 0 && c->close_waits) {
            c->close_waits = false;
            c->ended = true;
            c->end_err = c->close_err;
            post(h, HAL_NET_EV_CLOSED, c->close_err);
        }
    }
    bool ended = c->ended;
    bool room_again = !c->fake && n > 0;
    pthread_mutex_unlock(&s_mu);
#ifdef PDA_SIM_REAL_NET
    if (room_again)
        wake_thread(c); /* it may have stopped reading while the buffer was full */
#else
    (void)room_again;
#endif
    if (n == 0 && ended)
        return HAL_NET_E_CLOSED;
    return n;
}

void hal_net_close(int h)
{
    conn_t *c = conn(h);
    if (!c)
        return;
    if (c->fake) {
        if (c->web)
            web_fake_disconnect(h);
        else if (c->weather)
            weather_fake_disconnect(h);
        else if (c->telnet)
            telnet_fake_disconnect(h);
        else if (c->irc)
            irc_fake_disconnect(h);
        else if (c->pc)
            linkpc_fake_disconnect(h);
        else
            mail_fake_disconnect(h);
    }
#ifdef PDA_SIM_REAL_NET
    else {
        real_free(c);
    }
#endif
    /* Events still queued for this handle are ignored: the next connection gets another. */
    pthread_mutex_lock(&s_mu);
    free(c->pend);
    c->pend = NULL;
    c->pend_len = c->pend_cap = 0;
    c->close_waits = false;
    c->used = false;
    pthread_mutex_unlock(&s_mu);
}

int hal_net_cert(int h, uint8_t hash[32], bool *trusted)
{
    pthread_mutex_lock(&s_mu);
    conn_t *c = conn(h);
    int r = !c ? HAL_NET_E_CLOSED : !c->cert_have ? HAL_NET_E_TLS : HAL_NET_OK;
    if (r == HAL_NET_OK) {
        memcpy(hash, c->cert, 32);
        *trusted = c->cert_trusted;
    }
    pthread_mutex_unlock(&s_mu);
    return r;
}

/* ---- Listening (HAL_VERSION 7) --------------------------------------------------------- */

static uint16_t s_listen_port; /* the device listens (0: not) */
static int s_real_port;        /* net_sim_listen_real(): a real socket too */
static char s_adv_name[64], s_adv_service[40];
static uint16_t s_adv_port;

#ifdef PDA_SIM_REAL_NET
static int s_lfd = -1;
static pthread_t s_lth;
static bool s_lth_running;

/* Accepts real computers (Almanac Desktop) on 127.0.0.1 while the device listens. */
static void *listen_thread(void *arg)
{
    (void)arg;
    for (;;) {
        struct sockaddr_in a;
        socklen_t al = sizeof(a);
        int fd = accept(s_lfd, (struct sockaddr *)&a, &al);
        if (fd < 0)
            return NULL; /* closed: no longer listening */
        int h = new_conn();
        if (h < 0) {
            close(fd);
            continue;
        }
        conn_t *c = &s_conn[h % HAL_NET_MAX];
        c->accepted = true;
        c->fd = fd;
        unsigned char *ip = (unsigned char *)&a.sin_addr.s_addr;
        snprintf(c->peer, sizeof(c->peer), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        if (pipe(c->wake) != 0) {
            close(fd);
            c->used = false;
            continue;
        }
        fcntl(c->wake[0], F_SETFL, O_NONBLOCK);
        fcntl(c->wake[1], F_SETFL, O_NONBLOCK);
        if (pthread_create(&c->th, NULL, conn_thread, (void *)(intptr_t)h) != 0) {
            close(fd);
            c->used = false;
            continue;
        }
        c->th_running = true;
    }
}
#endif

void net_sim_listen_real(int port)
{
    s_real_port = port;
}

int hal_net_listen(uint16_t port)
{
    if (hal_wifi_state() != HAL_WIFI_CONNECTED)
        return HAL_NET_E_NO_NET;
    s_listen_port = port;
#ifdef PDA_SIM_REAL_NET
    if (s_real_port > 0 && s_lfd < 0) {
        s_lfd = socket(AF_INET, SOCK_STREAM, 0);
        int one = 1;
        setsockopt(s_lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((uint16_t)s_real_port)};
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (s_lfd < 0 || bind(s_lfd, (struct sockaddr *)&a, sizeof(a)) < 0 ||
            listen(s_lfd, 2) < 0 ||
            pthread_create(&s_lth, NULL, listen_thread, NULL) != 0) {
            fprintf(stderr, "net_sim: cannot listen on 127.0.0.1:%d\n", s_real_port);
            if (s_lfd >= 0)
                close(s_lfd);
            s_lfd = -1;
        } else {
            s_lth_running = true;
            fprintf(stderr, "net_sim: Wi-Fi sync listening on 127.0.0.1:%d\n", s_real_port);
        }
    }
#endif
    return HAL_NET_OK;
}

void hal_net_unlisten(void)
{
    s_listen_port = 0;
#ifdef PDA_SIM_REAL_NET
    if (s_lfd >= 0) {
        shutdown(s_lfd, SHUT_RDWR);
        close(s_lfd);
        s_lfd = -1;
        if (s_lth_running)
            pthread_join(s_lth, NULL);
        s_lth_running = false;
    }
#endif
}

bool hal_net_peer(int h, char *out, int cap)
{
    conn_t *c = conn(h);
    if (!c || !c->accepted)
        return false;
    snprintf(out, (size_t)cap, "%s", c->peer);
    return true;
}

void hal_net_advertise(const char *name, const char *service, uint16_t port, const char *txt)
{
    (void)txt;
    snprintf(s_adv_name, sizeof(s_adv_name), "%s", name ? name : "");
    snprintf(s_adv_service, sizeof(s_adv_service), "%s", service ? service : "");
    s_adv_port = name ? port : 0;
}

bool net_sim_listening(uint16_t *port, char *name, int cap)
{
    if (port)
        *port = s_listen_port;
    if (name)
        snprintf(name, (size_t)cap, "%s", s_adv_name);
    return s_listen_port != 0;
}

int net_sim_accept_fake(void)
{
    if (!s_listen_port)
        return HAL_NET_E_CONNECT;
    int h = new_conn();
    if (h < 0)
        return HAL_NET_E_BUSY;
    conn_t *c = &s_conn[h % HAL_NET_MAX];
    c->fake = c->pc = c->accepted = true;
    snprintf(c->peer, sizeof(c->peer), "192.168.1.30");
    post(h, HAL_NET_EV_ACCEPT, 0);
    return h;
}

void net_sim_reset(void)
{
    weather_fake_reset();
    web_fake_reset();
    irc_fake_reset();
    for (int i = 0; i < HAL_NET_MAX; i++)
        if (s_conn[i].used)
            hal_net_close(s_conn[i].handle);
}
