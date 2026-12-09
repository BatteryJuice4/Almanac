/*
 * web_fake.c — fake web servers and a Gemini capsule (web_fake.h).
 *
 *   www.test     http (80) and https (443, a trusted certificate): /hello, /json, /long
 *                (5000 bytes), /chunked, /gzip (gzip when asked for), /echo (any method:
 *                what came), /redirect (to /hello), /away (to http://plain.test/page),
 *                /loop (to itself), /cookie/set, /cookie/show, anything else 404
 *   plain.test   http only: /page
 *   self.test    https with a self-signed certificate (refused unless trusted on first use)
 *   gemini.test  Gemini (1965, self-signed): /, /next, others 51
 *   other names under .test: not found (HAL_NET_E_DNS)
 *
 * Each connection collects its request, answers and closes. Scripts: `web cert HOST`
 * (the host gets a new certificate), `web asked TEXT...` (the last request holds TEXT),
 * `web requests N` (requests since `web reset`), `web reset`.
 */
#include "web_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "net_sim.h"
#include "os/sha256.h"

static const unsigned char GZ_SQUEEZED[68] = {
    0x1F, 0x8B, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xFF, 0x0B, 0x2E, 0x2C, 0x4D,
    0x4D, 0xAD, 0x4A, 0x4D, 0x51, 0x28, 0x49, 0xAD, 0x28, 0x51, 0x48, 0x2B, 0xCA, 0xCF,
    0x55, 0x28, 0xC9, 0x48, 0x55, 0x48, 0x4B, 0xCC, 0x4E, 0x55, 0x28, 0x4F, 0x4D, 0x52,
    0x28, 0x4E, 0x2D, 0x2A, 0x4B, 0x2D, 0xD2, 0x53, 0x08, 0x1E, 0x55, 0x37, 0xAA, 0x6E,
    0x04, 0xAA, 0x03, 0x00, 0x88, 0xFB, 0xE1, 0x31, 0x20, 0x03, 0x00, 0x00,
};

#define REQ_MAX 8192
#define CONNS   4

typedef struct {
    bool used, gemini;
    int h;
    char host[32];
    int n;
    char req[REQ_MAX + 1];
} fconn_t;

static fconn_t s_c[CONNS];
static char s_last[REQ_MAX + 1];
static int s_requests;
static int s_cert_gen[4]; /* www, self, gemini, plain */

static int host_index(const char *host)
{
    static const char *const names[] = {"www.test", "self.test", "gemini.test", "plain.test"};
    for (int i = 0; i < 4; i++) {
        if (!strcasecmp(host, names[i])) {
            return i;
        }
    }
    return -1;
}

bool web_fake_match(const char *host, uint16_t port)
{
    size_t n = strlen(host);
    return n > 5 && !strcasecmp(host + n - 5, ".test") && strcasecmp(host, "bbs.test") != 0;
}

int web_fake_connect(int h, const char *host, uint16_t port, unsigned flags, uint8_t cert[32],
                     bool *trusted)
{
    int i = host_index(host);
    if (i < 0) {
        return HAL_NET_E_DNS;
    }
    bool tls = (flags & HAL_NET_TLS) != 0;
    bool ok = (i == 0 && ((port == 80 && !tls) || (port == 443 && tls))) ||
              (i == 1 && port == 443 && tls) || (i == 2 && port == 1965 && tls) ||
              (i == 3 && port == 80 && !tls);
    if (!ok) {
        return HAL_NET_E_CONNECT;
    }
    if (tls) {
        char seed[64];
        snprintf(seed, sizeof(seed), "fake certificate %s %d", host, s_cert_gen[i]);
        sha256_t s;
        sha256_init(&s);
        sha256_update(&s, seed, strlen(seed));
        sha256_final(&s, cert);
        *trusted = i == 0;
        if (!*trusted && !(flags & HAL_NET_TLS_ANY)) {
            return HAL_NET_E_CERT;
        }
    }
    for (int k = 0; k < CONNS; k++) {
        if (!s_c[k].used) {
            memset(&s_c[k], 0, sizeof(s_c[k]));
            s_c[k].used = true;
            s_c[k].h = h;
            s_c[k].gemini = i == 2;
            snprintf(s_c[k].host, sizeof(s_c[k].host), "%s", host);
            return HAL_NET_OK;
        }
    }
    return HAL_NET_E_BUSY;
}

static fconn_t *find(int h)
{
    for (int k = 0; k < CONNS; k++) {
        if (s_c[k].used && s_c[k].h == h) {
            return &s_c[k];
        }
    }
    return NULL;
}

/* The value of a request header, "" if none. */
static void header(const char *req, const char *name, char *out, int cap)
{
    out[0] = '\0';
    size_t nn = strlen(name);
    for (const char *l = strstr(req, "\r\n"); l && l[2] && !(l[2] == '\r' && l[3] == '\n');) {
        l += 2;
        if (!strncasecmp(l, name, nn) && l[nn] == ':') {
            const char *v = l + nn + 1;
            while (*v == ' ') {
                v++;
            }
            int vn = (int)strcspn(v, "\r\n");
            snprintf(out, (size_t)cap, "%.*s", vn, v);
            return;
        }
        l = strstr(l, "\r\n");
    }
}

static void send_text(int h, const char *t)
{
    net_sim_deliver(h, t, (int)strlen(t));
}

static void answer(int h, int status, const char *type, const char *extra, const void *body,
                   int len)
{
    static const char *const reason[] = {"OK", "Moved", "Not Found"};
    char head[512];
    int n = snprintf(head, sizeof(head),
                     "HTTP/1.1 %d %s\r\nServer: fake\r\nContent-Type: %s\r\nContent-Length: %d\r\n"
                     "%s\r\n",
                     status,
                     status == 200   ? reason[0]
                     : status == 404 ? reason[2]
                                     : reason[1],
                     type, len, extra ? extra : "");
    net_sim_deliver(h, head, n);
    if (len > 0) {
        net_sim_deliver(h, body, len);
    }
}

static void serve_http(fconn_t *c, const char *req, const char *body, int body_len)
{
    char method[12] = "", path[256] = "";
    sscanf(req, "%11s %255s", method, path);
    int h = c->h;
    bool head = !strcmp(method, "HEAD");
    char out[6000];
    if (!strcasecmp(c->host, "plain.test")) {
        if (!strcmp(path, "/page")) {
            static const char page[] = "<h1>Plain page</h1>\n<p>No TLS here.</p>\n";
            answer(h, 200, "text/html", NULL, page, head ? 0 : (int)sizeof(page) - 1);
        } else {
            answer(h, 404, "text/plain", NULL, "Not found\n", head ? 0 : 10);
        }
        return;
    }
    if (!strcmp(path, "/hello")) {
        static const char t[] = "Hello from the fake web.\n";
        answer(h, 200, "text/plain; charset=utf-8", NULL, t, head ? 0 : (int)sizeof(t) - 1);
    } else if (!strcmp(path, "/json")) {
        static const char t[] = "{\"name\":\"Almanac\",\"answer\":42}";
        answer(h, 200, "application/json", NULL, t, (int)sizeof(t) - 1);
    } else if (!strcmp(path, "/long")) {
        for (int i = 0; i < 5000; i++) {
            out[i] = i % 50 == 49 ? '\n' : 'x';
        }
        answer(h, 200, "text/plain", NULL, out, 5000);
    } else if (!strcmp(path, "/chunked")) {
        send_text(h, "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nTransfer-Encoding: chunked\r\n"
                     "\r\n8\r\nChunked \r\n7\r\nhello.\n\r\n0\r\n\r\n");
    } else if (!strcmp(path, "/gzip")) {
        char enc[64];
        header(req, "Accept-Encoding", enc, sizeof(enc));
        if (strstr(enc, "gzip")) {
            answer(h, 200, "text/plain", "Content-Encoding: gzip\r\n", GZ_SQUEEZED,
                   (int)sizeof(GZ_SQUEEZED));
        } else {
            answer(h, 200, "text/plain", NULL, "Not squeezed.\n", 14);
        }
    } else if (!strcmp(path, "/echo")) {
        char type[96], xkey[64];
        header(req, "Content-Type", type, sizeof(type));
        header(req, "X-Key", xkey, sizeof(xkey));
        int n = snprintf(out, sizeof(out), "method %s\nlength %d\ntype %s\nx-key %s\nbody %.*s\n",
                         method, body_len, type[0] ? type : "-", xkey[0] ? xkey : "-",
                         body_len < 2000 ? body_len : 2000, body ? body : "");
        answer(h, 200, "text/plain", NULL, out, n);
    } else if (!strcmp(path, "/redirect")) {
        answer(h, 302, "text/plain", "Location: /hello\r\n", NULL, 0);
    } else if (!strcmp(path, "/away")) {
        answer(h, 301, "text/plain", "Location: http://plain.test/page\r\n", NULL, 0);
    } else if (!strcmp(path, "/loop")) {
        answer(h, 302, "text/plain", "Location: /loop\r\n", NULL, 0);
    } else if (!strcmp(path, "/cookie/set")) {
        answer(h, 200, "text/plain",
               "Set-Cookie: session=abc123; Path=/\r\n"
               "Set-Cookie: keep=yes; Max-Age=3600; Path=/\r\n",
               "set\n", 4);
    } else if (!strcmp(path, "/cookie/show")) {
        char ck[256];
        header(req, "Cookie", ck, sizeof(ck));
        int n = snprintf(out, sizeof(out), "cookie: %s\n", ck[0] ? ck : "(none)");
        answer(h, 200, "text/plain", NULL, out, n);
    } else {
        answer(h, 404, "text/plain", NULL, head ? NULL : "Not found\n", head ? 0 : 10);
    }
}

static void serve_gemini(fconn_t *c, const char *line)
{
    const char *p = strstr(line, "://");
    p = p ? strchr(p + 3, '/') : NULL;
    if (!p || p[0] == '\r' || !strncmp(p, "/\r", 2)) {
        send_text(c->h, "20 text/gemini\r\n# Gemini test\n\nHello from the fake capsule.\n"
                        "=> /next The next page\n");
    } else if (!strncmp(p, "/next\r", 6)) {
        send_text(c->h, "20 text/gemini\r\n## Next\nThe end.\n");
    } else {
        send_text(c->h, "51 Not found\r\n");
    }
}

void web_fake_recv(int h, const void *data, int len)
{
    fconn_t *c = find(h);
    if (!c) {
        return;
    }
    if (c->n + len > REQ_MAX) {
        len = REQ_MAX - c->n;
    }
    memcpy(c->req + c->n, data, (size_t)len);
    c->n += len;
    c->req[c->n] = '\0';
    if (c->gemini) {
        if (!strstr(c->req, "\r\n")) {
            return;
        }
    } else {
        char *end = strstr(c->req, "\r\n\r\n");
        if (!end) {
            return;
        }
        char cl[16];
        *end = '\0';
        header(c->req, "Content-Length", cl, sizeof(cl));
        *end = '\r';
        int want = atoi(cl), have = c->n - (int)(end + 4 - c->req);
        if (have < want && c->n < REQ_MAX) {
            return;
        }
    }
    s_requests++;
    memcpy(s_last, c->req, (size_t)c->n + 1);
    if (c->gemini) {
        serve_gemini(c, c->req);
    } else {
        char *end = strstr(c->req, "\r\n\r\n");
        end[2] = '\0'; /* the headers end with their last CR LF */
        serve_http(c, c->req, end + 4, c->n - (int)(end + 4 - c->req));
    }
    c->used = false;
    net_sim_closed(h, 0);
}

void web_fake_disconnect(int h)
{
    fconn_t *c = find(h);
    if (c) {
        c->used = false;
    }
}

void web_fake_reset(void)
{
    memset(s_c, 0, sizeof(s_c));
    memset(s_cert_gen, 0, sizeof(s_cert_gen));
    s_requests = 0;
    s_last[0] = '\0';
}

bool web_fake_command(int argc, char **argv, const char **why)
{
    static char msg[240];
    if (!strcmp(argv[0], "cert") && argc == 2 && host_index(argv[1]) >= 0) {
        s_cert_gen[host_index(argv[1])]++;
        return true;
    }
    if (!strcmp(argv[0], "reset") && argc == 1) {
        s_requests = 0;
        s_last[0] = '\0';
        return true;
    }
    if (!strcmp(argv[0], "requests") && argc == 2) {
        if (s_requests != atoi(argv[1])) {
            snprintf(msg, sizeof(msg), "web requests: %d, not %s", s_requests, argv[1]);
            *why = msg;
            return false;
        }
        return true;
    }
    if (!strcmp(argv[0], "asked") && argc >= 2) {
        char want[160] = "";
        for (int i = 1; i < argc; i++) {
            snprintf(want + strlen(want), sizeof(want) - strlen(want), "%s%s", i > 1 ? " " : "",
                     argv[i]);
        }
        if (!strstr(s_last, want)) {
            snprintf(msg, sizeof(msg), "web asked: the last request lacks \"%s\"", want);
            *why = msg;
            return false;
        }
        return true;
    }
    *why = "web: cert HOST | asked TEXT... | requests N | reset";
    return false;
}
