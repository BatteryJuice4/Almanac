/*
 * web_fake.c — fake web servers and a Gemini capsule (web_fake.h).
 *
 *   www.test     http (80) and https (443, a trusted certificate): /hello, /json, /long
 *                (5000 bytes), /chunked, /gzip (gzip when asked for), /echo (any method:
 *                what came, and the query if there is one), /redirect (to /hello), /away (to http://plain.test/page),
 *                /loop (to itself), /cookie/set, /cookie/show, anything else 404
 *   plain.test   http only: /page
 *   self.test    https with a self-signed certificate (refused unless trusted on first use)
 *   gemini.test  Gemini (1965, self-signed): /, /next, /search (10: asks for input; with a
 *                query, a page saying it), others 51
 *   dav.test     https (a trusted certificate): a CalDAV / CardDAV server (dav_fake.c)
 *   gopher.test  Gopher (70, no TLS): "" or "/" the menu, "/about.txt" a text file, "/search" a
 *                search (with a TAB and words: a menu of results), others an error item
 *   other names under .test: not found (HAL_NET_E_DNS)
 *
 * Each connection collects its request, answers and closes. Scripts: `web cert HOST`
 * (the host gets a new certificate), `web asked TEXT...` (the last request holds TEXT),
 * `web requests N` (requests since `web reset`), `web reset`, `web serve HOST PATH FILE
 * [TYPE]` (a file from the PC answers PATH on www.test, plain.test, gemini.test or gopher.test,
 * as it is: apps' own test pages).
 */
#include "web_fake.h"

#include "dav_fake.h"

#include <dirent.h>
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

#define REQ_MAX 65536 /* a vCard with a photo, put to dav.test */
#define CONNS   4

typedef struct {
    bool used, gemini, gopher, pretend;
    int h;
    char host[64];
    int n;
    char req[REQ_MAX + 1];
} fconn_t;

typedef struct {
    char host[64], path[128], type[64];
    char *body; /* (not NULL while used: "" for an empty answer) */
    int len;
    int status;  /* 200, or the pretended answer's */
    bool prefix; /* the path ended with '*': anything starting with the rest */
} served_t;
#define SERVED_MAX 64
static served_t s_served[SERVED_MAX];

static fconn_t s_c[CONNS];
static char s_last[REQ_MAX + 1];
static int s_requests;
static int s_cert_gen[6]; /* www, self, gemini, plain, dav, gopher */

/* `web pretend`: any host answered from files (Almanac Studio's pretend web responses). */
typedef struct {
    char host[64];
    uint16_t port;
    bool tls;
} pretend_t;
#define PRETEND_MAX 16
static pretend_t s_pretend[PRETEND_MAX];

static const pretend_t *pretended(const char *host, uint16_t port)
{
    for (int i = 0; i < PRETEND_MAX; i++) {
        if (s_pretend[i].host[0] && !strcasecmp(s_pretend[i].host, host) && s_pretend[i].port == port) {
            return &s_pretend[i];
        }
    }
    return NULL;
}

static int host_index(const char *host)
{
    static const char *const names[] = {"www.test",  "self.test", "gemini.test",
                                        "plain.test", "dav.test",  "gopher.test"};
    for (int i = 0; i < 6; i++) {
        if (!strcasecmp(host, names[i])) {
            return i;
        }
    }
    return -1;
}

bool web_fake_match(const char *host, uint16_t port)
{
    size_t n = strlen(host);
    return (n > 5 && !strcasecmp(host + n - 5, ".test") && strcasecmp(host, "bbs.test") != 0) ||
           pretended(host, port);
}

int web_fake_connect(int h, const char *host, uint16_t port, unsigned flags, uint8_t cert[32],
                     bool *trusted)
{
    int i = host_index(host);
    bool tls = (flags & HAL_NET_TLS) != 0;
    const pretend_t *pt = pretended(host, port);
    if (pt) {
        if (pt->tls != tls) {
            return HAL_NET_E_CONNECT;
        }
        if (tls) {
            char seed[96];
            snprintf(seed, sizeof(seed), "pretend certificate %s", host);
            sha256_t s;
            sha256_init(&s);
            sha256_update(&s, seed, strlen(seed));
            sha256_final(&s, cert);
            *trusted = true;
        }
        i = 0; /* answered like www.test, from the files only */
    } else if (i < 0) {
        return HAL_NET_E_DNS;
    }
    bool ok = pt != NULL || /* a pretended host answers on the port it was given */
              (i == 0 && ((port == 80 && !tls) || (port == 443 && tls))) ||
              (i == 1 && port == 443 && tls) || (i == 2 && port == 1965 && tls) ||
              (i == 3 && port == 80 && !tls) || (i == 4 && port == 443 && tls) ||
              (i == 5 && port == 70 && !tls);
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
        *trusted = i == 0 || i == 4;
        if (!*trusted && !(flags & HAL_NET_TLS_ANY)) {
            return HAL_NET_E_CERT;
        }
    }
    for (int k = 0; k < CONNS; k++) {
        if (!s_c[k].used) {
            memset(&s_c[k], 0, sizeof(s_c[k]));
            s_c[k].used = true;
            s_c[k].h = h;
            s_c[k].pretend = pt != NULL;
            s_c[k].gemini = i == 2 && !pt;
            s_c[k].gopher = i == 5 && !pt;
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
    static const char *const reason[] = {"OK", "Moved", "Not Found", "Error"};
    char head[512];
    int n = snprintf(head, sizeof(head),
                     "HTTP/1.1 %d %s\r\nServer: fake\r\nContent-Type: %s\r\nContent-Length: %d\r\n"
                     "%s\r\n",
                     status,
                     status < 300    ? reason[0]
                     : status == 404 ? reason[2]
                     : status >= 400 ? reason[3]
                                     : reason[1],
                     type, len, extra ? extra : "");
    net_sim_deliver(h, head, n);
    if (len > 0) {
        net_sim_deliver(h, body, len);
    }
}

/* A file `web serve` registered for host and path (the query counts if given). */
static const served_t *served(const char *host, const char *path)
{
    for (int i = 0; i < SERVED_MAX; i++) {
        const served_t *s = &s_served[i];
        size_t n = strlen(s->path);
        if (s->body && !strcasecmp(s->host, host) && !strncmp(s->path, path, n) &&
            (s->prefix || path[n] == 0 || path[n] == '\r' || (path[n] == '?' && !strchr(s->path, '?')))) {
            return s;
        }
    }
    return NULL;
}

static void serve_http(fconn_t *c, const char *req, const char *body, int body_len)
{
    char method[12] = "", path[256] = "";
    sscanf(req, "%11s %255s", method, path);
    int h = c->h;
    bool head = !strcmp(method, "HEAD");
    char out[6000];
    if (!strcasecmp(c->host, "dav.test")) {
        dav_fake_serve(h, method, path, req, body, body_len);
        return;
    }
    const served_t *sv = served(c->host, path);
    if (sv) {
        if (c->pretend) {
            LOG_I("web", "pretend: %s %s%s: %d", method, c->host, path, sv->status);
        }
        answer(h, sv->status, sv->type, NULL, sv->body, head ? 0 : sv->len);
        return;
    }
    if (c->pretend) { /* a pretended host answers only what it was given */
        static const char t[] = "No pretend answer for this address.\n";
        LOG_W("web", "pretend: %s %s%s: none, 404", method, c->host, path);
        answer(h, 404, "text/plain", NULL, t, head ? 0 : (int)sizeof(t) - 1);
        return;
    }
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
    } else if (!strncmp(path, "/echo", 5) && (path[5] == 0 || path[5] == '?')) {
        char type[96], xkey[64];
        header(req, "Content-Type", type, sizeof(type));
        header(req, "X-Key", xkey, sizeof(xkey));
        int n = snprintf(out, sizeof(out), "method %s\nlength %d\ntype %s\nx-key %s\nbody %.*s\n",
                         method, body_len, type[0] ? type : "-", xkey[0] ? xkey : "-",
                         body_len < 2000 ? body_len : 2000, body ? body : "");
        if (path[5] == '?' && n < (int)sizeof(out)) /* a form sent with GET */
            n += snprintf(out + n, sizeof(out) - (size_t)n, "query %s\n", path + 6);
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
    const served_t *sv = p ? served(c->host, p) : NULL;
    if (sv) {
        char head[96];
        snprintf(head, sizeof(head), "20 %s\r\n", sv->type);
        send_text(c->h, head);
        net_sim_deliver(c->h, sv->body, sv->len);
        return;
    }
    if (p && !strncmp(p, "/search?", 8)) {
        char out[300];
        const char *q = p + 8, *e = strstr(q, "\r");
        snprintf(out, sizeof(out), "20 text/gemini\r\n# Results\nYou searched for: %.*s\n",
                 e ? (int)(e - q) : 0, q);
        send_text(c->h, out);
        return;
    }
    if (p && !strncmp(p, "/search\r", 8)) {
        send_text(c->h, "10 Search for\r\n");
        return;
    }
    if (!p || p[0] == '\r' || !strncmp(p, "/\r", 2)) {
        send_text(c->h, "20 text/gemini\r\n# Gemini test\n\nHello from the fake capsule.\n"
                        "=> /next The next page\n");
    } else if (!strncmp(p, "/next\r", 6)) {
        send_text(c->h, "20 text/gemini\r\n## Next\nThe end.\n");
    } else {
        send_text(c->h, "51 Not found\r\n");
    }
}

/* A Gopher request: a selector, then a TAB and the words for a search, then CR LF. */
static void serve_gopher(fconn_t *c, char *line)
{
    line[strcspn(line, "\r\n")] = '\0';
    char *tab = strchr(line, '\t');
    if (tab) {
        *tab++ = '\0';
    }
    const served_t *sv = line[0] == '/' ? served(c->host, line) : NULL;
    if (sv) {
        net_sim_deliver(c->h, sv->body, sv->len);
        return;
    }
    if (!line[0] || !strcmp(line, "/")) {
        send_text(c->h, "iWelcome to the fake gopher hole.\t\terror.host\t1\r\n"
                        "i\t\terror.host\t1\r\n"
                        "0About this place\t/about.txt\tgopher.test\t70\r\n"
                        "1More things\t/more\tgopher.test\t70\r\n"
                        "7Search the hole\t/search\tgopher.test\t70\r\n"
                        "hThe fake web\tURL:https://www.test/hello\tgopher.test\t70\r\n"
                        "9A program\t/prog.bin\tgopher.test\t70\r\n"
                        ".\r\n");
    } else if (!strcmp(line, "/about.txt")) {
        send_text(c->h, "About this place\r\n\r\nA gopher hole for the simulator's tests.\r\n.\r\n");
    } else if (!strcmp(line, "/more")) {
        send_text(c->h, "iNothing more here.\t\terror.host\t1\r\n"
                        "1Back to the top\t/\tgopher.test\t70\r\n.\r\n");
    } else if (!strcmp(line, "/search") && tab) {
        char out[300];
        snprintf(out, sizeof(out), "iResults for %.60s\t\terror.host\t1\r\n"
                                   "0A match\t/about.txt\tgopher.test\t70\r\n.\r\n", tab);
        send_text(c->h, out);
    } else {
        send_text(c->h, "3Not found\t\terror.host\t1\r\n.\r\n");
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
    if (c->gemini || c->gopher) {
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
    } else if (c->gopher) {
        serve_gopher(c, c->req);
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
    for (int i = 0; i < SERVED_MAX; i++) {
        free(s_served[i].body);
    }
    memset(s_served, 0, sizeof(s_served));
    memset(s_c, 0, sizeof(s_c));
    memset(s_cert_gen, 0, sizeof(s_cert_gen));
    memset(s_pretend, 0, sizeof(s_pretend));
    s_requests = 0;
    s_last[0] = '\0';
    dav_fake_reset();
}

bool web_fake_command(int argc, char **argv, const char **why);

/* A path given as one word: %20 a space, %25 a %. */
static void unspace(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    for (const char *q = in; *q && o + 1 < cap; q++) {
        if (q[0] == '%' && q[1] == '2' && (q[2] == '0' || q[2] == '5')) {
            out[o++] = q[2] == '0' ? ' ' : '%';
            q += 2;
        } else {
            out[o++] = *q;
        }
    }
    out[o] = '\0';
}

static bool serve_dir(const char *host, const char *prefix, const char *dir, const char *rel,
                      const char **why)
{
    char path[512];
    snprintf(path, sizeof(path), "%s%s%s", dir, rel[0] ? "/" : "", rel);
    DIR *d = opendir(path);
    if (!d) {
        *why = "web serve-dir: cannot read the folder";
        return false;
    }
    bool ok = true;
    struct dirent *de;
    while (ok && (de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') {
            continue;
        }
        char sub[256], full[768], url[300];
        snprintf(sub, sizeof(sub), "%s%s%s", rel, rel[0] ? "/" : "", de->d_name);
        snprintf(full, sizeof(full), "%s/%s", dir, sub);
        DIR *isdir = opendir(full);
        if (isdir) {
            closedir(isdir);
            ok = serve_dir(host, prefix, dir, sub, why);
            continue;
        }
        snprintf(url, sizeof(url), "%s/%s", prefix, sub);
        char *args[] = {"serve", (char *)host, url, full};
        ok = web_fake_command(4, args, why);
    }
    closedir(d);
    return ok;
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
    if (!strcmp(argv[0], "pretend-clear") && argc == 1) {
        for (int i = 0; i < SERVED_MAX; i++) {
            bool mine = false;
            for (int k = 0; k < PRETEND_MAX; k++) {
                mine |= s_pretend[k].host[0] && s_served[i].body && !strcasecmp(s_pretend[k].host, s_served[i].host);
            }
            if (mine) {
                free(s_served[i].body);
                memset(&s_served[i], 0, sizeof(s_served[i]));
            }
        }
        memset(s_pretend, 0, sizeof(s_pretend));
        return true;
    }
    if (!strcmp(argv[0], "pretend") && argc >= 3 && argc <= 5) {
        /* pretend URL FILE|- [STATUS] [TYPE]: URL is http(s)://host[:port]/path, '*' at its end
         * matching the rest; the host answers nothing else (404) */
        const char *u = argv[1];
        bool tls = !strncasecmp(u, "https://", 8);
        if (!tls && strncasecmp(u, "http://", 7)) {
            *why = "web pretend: the address must start with http:// or https://";
            return false;
        }
        u += tls ? 8 : 7;
        const char *slash = strchr(u, '/');
        char host[64], path[128];
        int hl = slash ? (int)(slash - u) : (int)strlen(u);
        snprintf(host, sizeof(host), "%.*s", hl, u);
        snprintf(path, sizeof(path), "%s", slash ? slash : "/");
        uint16_t port = tls ? 443 : 80;
        char *colon = strchr(host, ':');
        if (colon) {
            port = (uint16_t)atoi(colon + 1);
            *colon = '\0';
        }
        if (!host[0] || hl >= (int)sizeof(host)) {
            *why = "web pretend: no host";
            return false;
        }
        bool prefix = false;
        size_t pl = strlen(path);
        if (pl && path[pl - 1] == '*') {
            path[pl - 1] = '\0';
            prefix = true;
        }
        if (!pretended(host, port)) {
            int k = 0;
            while (k < PRETEND_MAX && s_pretend[k].host[0]) {
                k++;
            }
            if (k == PRETEND_MAX) {
                *why = "web pretend: 16 hosts at most";
                return false;
            }
            snprintf(s_pretend[k].host, sizeof(s_pretend[k].host), "%s", host);
            s_pretend[k].port = port;
            s_pretend[k].tls = tls;
        }
        int slot = -1;
        for (int i = 0; i < SERVED_MAX; i++) {
            if (s_served[i].body && !strcasecmp(s_served[i].host, host) && !strcmp(s_served[i].path, path) &&
                s_served[i].prefix == prefix) {
                slot = i;
                break;
            }
            if (!s_served[i].body && slot < 0) {
                slot = i;
            }
        }
        if (slot < 0) {
            *why = "web pretend: 64 answers at most";
            return false;
        }
        char *body = NULL;
        long len = 0;
        if (strcmp(argv[2], "-")) {
            char name[1024];
            unspace(argv[2], name, sizeof(name));
            FILE *f = fopen(name, "rb");
            if (!f) {
                snprintf(msg, sizeof(msg), "web pretend: cannot read %s", argv[2]);
                *why = msg;
                return false;
            }
            fseek(f, 0, SEEK_END);
            len = ftell(f);
            fseek(f, 0, SEEK_SET);
            body = malloc((size_t)len + 1);
            len = (long)fread(body, 1, (size_t)len, f);
            fclose(f);
        } else {
            body = calloc(1, 1);
        }
        served_t *s = &s_served[slot];
        free(s->body);
        memset(s, 0, sizeof(*s));
        s->body = body;
        s->len = (int)len;
        /* [STATUS] [TYPE]: a number is the status, anything else the type */
        const char *given_type = NULL;
        s->status = 200;
        for (int a = 3; a < argc; a++) {
            if (argv[a][0] >= '0' && argv[a][0] <= '9') {
                s->status = atoi(argv[a]);
            } else {
                given_type = argv[a];
            }
        }
        s->prefix = prefix;
        snprintf(s->host, sizeof(s->host), "%s", host);
        snprintf(s->path, sizeof(s->path), "%s", path);
        const char *ext = strrchr(argv[2], '.');
        const char *type = given_type                      ? given_type
                           : ext && !strcmp(ext, ".json")  ? "application/json"
                           : ext && !strcmp(ext, ".html")  ? "text/html; charset=utf-8"
                           : ext && !strcmp(ext, ".xml")   ? "application/xml"
                           : ext && !strcmp(ext, ".png")   ? "image/png"
                           : ext && !strcmp(ext, ".jpg")   ? "image/jpeg"
                                                           : "text/plain; charset=utf-8";
        snprintf(s->type, sizeof(s->type), "%s", type);
        if (s->status < 100 || s->status > 599) {
            s->status = 200;
        }
        return true;
    }
    if (!strcmp(argv[0], "serve-dir") && argc == 4) {
        /* serve-dir HOST PREFIX DIR: every file under DIR at PREFIX/<its path> (an app
         * store source, docs/store.md) */
        char dir[1024];
        unspace(argv[3], dir, sizeof(dir));
        return serve_dir(argv[1], argv[2], dir, "", why);
    }
    if (!strcmp(argv[0], "serve") && (argc == 4 || argc == 5)) {
        int slot = -1;
        for (int i = 0; i < SERVED_MAX; i++) {
            if (s_served[i].body && !strcasecmp(s_served[i].host, argv[1]) &&
                !strcmp(s_served[i].path, argv[2])) {
                slot = i; /* replaced */
                break;
            }
            if (!s_served[i].body && slot < 0) {
                slot = i;
            }
        }
        FILE *f = fopen(argv[3], "rb");
        if (slot < 0 || !f || host_index(argv[1]) < 0 || argv[2][0] != '/') {
            if (f) {
                fclose(f);
            }
            snprintf(msg, sizeof(msg), "web serve: cannot serve %s at %s%s", argv[3], argv[1],
                     argv[2]);
            *why = msg;
            return false;
        }
        served_t *s = &s_served[slot];
        free(s->body);
        s->status = 200;
        s->prefix = false;
        fseek(f, 0, SEEK_END);
        s->len = (int)ftell(f);
        fseek(f, 0, SEEK_SET);
        s->body = malloc((size_t)s->len + 1);
        s->len = (int)fread(s->body, 1, (size_t)s->len, f);
        fclose(f);
        snprintf(s->host, sizeof(s->host), "%s", argv[1]);
        snprintf(s->path, sizeof(s->path), "%s", argv[2]);
        const char *ext = strrchr(argv[3], '.');
        const char *type = argc == 5                      ? argv[4]
                           : ext && !strcmp(ext, ".html") ? "text/html; charset=utf-8"
                           : ext && !strcmp(ext, ".gmi")  ? "text/gemini"
                           : ext && !strcmp(ext, ".txt")  ? "text/plain; charset=utf-8"
                           : ext && !strcmp(ext, ".png")  ? "image/png"
                           : ext && !strcmp(ext, ".jpg")  ? "image/jpeg"
                           : ext && !strcmp(ext, ".gif")  ? "image/gif"
                                                          : "application/octet-stream";
        snprintf(s->type, sizeof(s->type), "%s", type);
        return true;
    }
    *why = "web: cert HOST | asked TEXT... | requests N | reset | serve HOST PATH FILE [TYPE] | pretend URL FILE "
           "[STATUS] [TYPE] | pretend-clear";
    return false;
}
