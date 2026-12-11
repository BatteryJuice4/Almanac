/*
 * http.c — the HTTP client (http.h).
 */
#include "os/http.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "os/dt.h"

#define TAG "http"

enum { S_STATUS, S_HEADERS, S_BODY, S_CHUNK_SIZE, S_CHUNK_DATA, S_CHUNK_CRLF, S_TRAILER, S_END };

/* ---- Pure parts ---- */

bool http_split_url(const char *url, char *host, int host_cap, char *path, int path_cap)
{
    static const char https[] = "https://";
    if (strncmp(url, https, sizeof(https) - 1) != 0) {
        return false;
    }
    const char *h = url + sizeof(https) - 1, *slash = strchr(h, '/');
    int hn = slash ? (int)(slash - h) : (int)strlen(h);
    if (hn == 0 || hn >= host_cap || memchr(h, '@', (size_t)hn) || memchr(h, ':', (size_t)hn)) {
        return false; /* no user names or other ports */
    }
    const char *p = slash ? slash : "/";
    if ((int)strlen(p) >= path_cap) {
        return false;
    }
    memcpy(host, h, (size_t)hn);
    host[hn] = '\0';
    strcpy(path, p);
    return true;
}

bool http_parse_url(const char *url, bool *tls, char *host, int host_cap, uint16_t *port,
                    char *path, int path_cap)
{
    const char *h;
    if (strncasecmp(url, "https://", 8) == 0) {
        *tls = true;
        h = url + 8;
    } else if (strncasecmp(url, "http://", 7) == 0) {
        *tls = false;
        h = url + 7;
    } else {
        return false;
    }
    for (const char *c = url; *c; c++) {
        if ((unsigned char)*c <= ' ' || *c == 0x7F) {
            return false;
        }
    }
    int hn = (int)strcspn(h, "/?#");
    const char *colon = memchr(h, ':', (size_t)hn);
    int name_n = colon ? (int)(colon - h) : hn;
    if (name_n == 0 || name_n >= host_cap || memchr(h, '@', (size_t)hn)) {
        return false;
    }
    long p = *tls ? 443 : 80;
    if (colon) {
        char *end;
        p = strtol(colon + 1, &end, 10);
        if (end != h + hn || end == colon + 1 || p < 1 || p > 65535) {
            return false;
        }
    }
    const char *rest = h + hn;
    int rn = (int)strcspn(rest, "#");
    bool slash = rn > 0 && rest[0] == '/';
    if (rn + (slash ? 0 : 1) >= path_cap) {
        return false;
    }
    for (int i = 0; i < name_n; i++) {
        host[i] = (char)tolower((unsigned char)h[i]);
    }
    host[name_n] = '\0';
    *port = (uint16_t)p;
    int o = 0;
    if (!slash) {
        path[o++] = '/'; /* "http://host?q" -> "/?q" */
    }
    memcpy(path + o, rest, (size_t)rn);
    path[o + rn] = '\0';
    return true;
}

void http_url(const http_t *r, char *out, int cap)
{
    bool std = r->port == 0 || r->port == (r->tls ? 443 : 80);
    char port[8] = "";
    if (!std) {
        snprintf(port, sizeof(port), ":%u", (unsigned)r->port);
    }
    snprintf(out, (size_t)cap, "%s://%s%s%s", r->tls ? "https" : "http", r->host, port, r->path);
}

bool http_resolve(const http_t *r, const char *loc, char *out, int cap)
{
    int n;
    if (strncasecmp(loc, "http://", 7) == 0 || strncasecmp(loc, "https://", 8) == 0) {
        n = snprintf(out, (size_t)cap, "%s", loc);
    } else if (loc[0] == '/' && loc[1] == '/') {
        n = snprintf(out, (size_t)cap, "%s:%s", r->tls ? "https" : "http", loc);
    } else {
        char base[HTTP_URL_MAX];
        http_t root = *r;
        if (loc[0] == '/') {
            root.path[0] = '\0';
        } else { /* relative: beside the current page */
            int qn = (int)strcspn(root.path, "?");
            root.path[qn] = '\0';
            char *slash = strrchr(root.path, '/');
            if (slash) {
                slash[1] = '\0';
            }
        }
        http_url(&root, base, sizeof(base));
        n = snprintf(out, (size_t)cap, "%s%s", base, loc);
    }
    return n > 0 && n < cap;
}

int64_t http_parse_date(const char *s)
{
    /* IMF-fixdate, the only form servers send today: "Sun, 06 Nov 1994 08:49:37 GMT" */
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char wd[4], mon[4], zone[4];
    int d, y, hh, mm, ss;
    if (sscanf(s, "%3s, %d %3s %d %d:%d:%d %3s", wd, &d, mon, &y, &hh, &mm, &ss, zone) != 8 ||
        strcmp(zone, "GMT") != 0) {
        return 0;
    }
    const char *m = strstr(months, mon);
    if (!m || (m - months) % 3 || d < 1 || d > 31 || y < 1970 || hh > 23 || mm > 59 || ss > 60) {
        return 0;
    }
    int month = (int)(m - months) / 3 + 1;
    return (int64_t)dt_days_from_civil(y, month, d) * 86400 + hh * 3600 + mm * 60 + ss;
}

/* Whether the caller's headers already have this one (theirs wins). */
static bool caller_has(const http_t *r, const char *name)
{
    size_t nn = strlen(name);
    for (const char *l = r->headers; l && *l;) {
        if (strncasecmp(l, name, nn) == 0 && l[nn] == ':') {
            return true;
        }
        const char *e = strstr(l, "\r\n");
        l = e ? e + 2 : NULL;
    }
    return false;
}

int http_request_text(const http_t *r, char *out, int cap)
{
    char host[HTTP_HOST_MAX + 8];
    if (r->port && r->port != (r->tls ? 443 : 80)) {
        snprintf(host, sizeof(host), "%s:%u", r->host, (unsigned)r->port);
    } else {
        snprintf(host, sizeof(host), "%s", r->host);
    }
    int n = snprintf(out, (size_t)cap, "%s %s HTTP/1.1\r\nHost: %s\r\n",
                     r->method[0] ? r->method : "GET", r->path, host);
#define ADD(...)                                                                                   \
    do {                                                                                           \
        if (n < 0 || n >= cap) {                                                                   \
            return 0;                                                                              \
        }                                                                                          \
        n += snprintf(out + n, (size_t)(cap - n), __VA_ARGS__);                                    \
    } while (0)
    if (!caller_has(r, "User-Agent")) {
        ADD("User-Agent: " HTTP_USER_AGENT "\r\n");
    }
    if (!caller_has(r, "Accept")) {
        ADD("Accept: %s\r\n", r->accept[0] ? r->accept : "*/*");
    }
    if (r->gzip && !caller_has(r, "Accept-Encoding")) {
        ADD("Accept-Encoding: gzip\r\n");
    }
    ADD("Connection: close\r\n");
    if (r->if_modified[0]) {
        ADD("If-Modified-Since: %s\r\n", r->if_modified);
    }
    if (r->cookies && n >= 0 && n < cap) {
        char c[1024];
        if (r->cookies(r->ctx, r, c, sizeof(c)) > 0) {
            ADD("Cookie: %s\r\n", c);
        }
    }
    if (r->send_body || !strcmp(r->method, "POST") || !strcmp(r->method, "PUT") ||
        !strcmp(r->method, "PATCH")) {
        ADD("Content-Length: %d\r\n", r->send_body ? r->send_len : 0);
    }
    if (r->headers) {
        ADD("%s", r->headers);
    }
    ADD("\r\n");
#undef ADD
    return n > 0 && n < cap ? n : 0;
}

void http_reset_answer(http_t *r, char *body, int cap)
{
    r->status = 0;
    r->err = 0;
    r->body = body;
    r->cap = cap;
    r->len = 0;
    if (body && cap > 0) {
        body[0] = '\0';
    }
    r->last_modified[0] = '\0';
    r->expires = 0;
    r->location[0] = '\0';
    r->content_type[0] = '\0';
    r->content_encoding[0] = '\0';
    r->state = S_STATUS;
    r->line_n = 0;
    r->content_length = -1;
    r->chunked = false;
    r->chunk_left = 0;
}

static bool fail(http_t *r, int err)
{
    if (!r->err) {
        r->err = err;
    }
    r->state = S_END;
    return false;
}

static bool body_add(http_t *r, const char *d, int n)
{
    if (r->limit > 0 && r->len + n > r->limit) {
        return fail(r, HTTP_E_TOO_BIG);
    }
    if (r->sink) {
        if (r->sink(r->ctx, d, n) < 0) {
            return fail(r, HTTP_E_MEM);
        }
        r->len += n;
        return true;
    }
    if (r->len + n >= r->cap) {
        if (!r->grow) {
            return fail(r, HTTP_E_TOO_BIG);
        }
        int cap = 0;
        char *b = r->grow(r->ctx, r->body, r->len, r->len + n + 1, &cap);
        if (!b || cap < r->len + n + 1) {
            return fail(r, HTTP_E_MEM);
        }
        r->body = b;
        r->cap = cap;
    }
    memcpy(r->body + r->len, d, (size_t)n);
    r->len += n;
    r->body[r->len] = '\0';
    return true;
}

static bool header(http_t *r, const char *l)
{
    const char *colon = strchr(l, ':');
    if (!colon) {
        return true; /* not a header: ignored */
    }
    int kn = (int)(colon - l);
    const char *v = colon + 1;
    while (*v == ' ' || *v == '\t') {
        v++;
    }
#define IS(name) (kn == (int)sizeof(name) - 1 && strncasecmp(l, name, (size_t)kn) == 0)
    if (IS("Content-Length")) {
        char *end;
        long n = strtol(v, &end, 10);
        if (end == v || n < 0) {
            return fail(r, HTTP_E_PROTO);
        }
        r->content_length = n > INT32_MAX ? INT32_MAX : (int32_t)n;
    } else if (IS("Transfer-Encoding")) {
        r->chunked = strstr(v, "chunked") != NULL;
    } else if (IS("Last-Modified")) {
        snprintf(r->last_modified, sizeof(r->last_modified), "%s", v);
    } else if (IS("Expires")) {
        r->expires = http_parse_date(v);
    } else if (IS("Location")) {
        snprintf(r->location, sizeof(r->location), "%s", v);
    } else if (IS("Content-Type")) {
        snprintf(r->content_type, sizeof(r->content_type), "%s", v);
    } else if (IS("Content-Encoding")) {
        snprintf(r->content_encoding, sizeof(r->content_encoding), "%s", v);
    }
#undef IS
    if (r->on_header) {
        char name[64];
        snprintf(name, sizeof(name), "%.*s", kn < 63 ? kn : 63, l);
        r->on_header(r->ctx, r, name, v);
    }
    return true;
}

/* A whole line (without its CR LF) in the status, header, chunk-size or trailer part. */
static bool line_done(http_t *r)
{
    const char *l = r->line;
    switch (r->state) {
    case S_STATUS: {
        int major, minor, status;
        if (sscanf(l, "HTTP/%d.%d %d", &major, &minor, &status) != 3 || major != 1 ||
            status < 100 || status > 999) {
            return fail(r, HTTP_E_PROTO);
        }
        r->status = status;
        r->state = S_HEADERS;
        if (r->on_header && status >= 200) {
            r->on_header(r->ctx, r, NULL, NULL);
        }
        return true;
    }
    case S_HEADERS:
        if (l[0]) {
            return header(r, l);
        }
        if (r->status >= 100 && r->status < 200) { /* 100 Continue: the real one follows */
            r->state = S_STATUS;
            return true;
        }
        if (r->head || r->status == 204 || r->status == 304 || r->content_length == 0) {
            r->state = S_END;
            return false;
        }
        r->state = r->chunked ? S_CHUNK_SIZE : S_BODY;
        return true;
    case S_CHUNK_SIZE: {
        char *end;
        long n = strtol(l, &end, 16);
        if (end == l || n < 0 || n > INT32_MAX) {
            return fail(r, HTTP_E_PROTO);
        }
        if (n == 0) {
            r->state = S_TRAILER;
            return true;
        }
        r->chunk_left = (int32_t)n;
        r->state = S_CHUNK_DATA;
        return true;
    }
    case S_CHUNK_CRLF:
        if (l[0]) {
            return fail(r, HTTP_E_PROTO);
        }
        r->state = S_CHUNK_SIZE;
        return true;
    case S_TRAILER:
        if (!l[0]) {
            r->state = S_END;
            return false;
        }
        return true;
    default:
        return false;
    }
}

bool http_feed(http_t *r, const char *data, int len)
{
    for (int i = 0; i < len;) {
        if (r->state == S_END) {
            return false;
        }
        if (r->state == S_BODY) {
            int n = len - i;
            if (r->content_length >= 0 && n > r->content_length - r->len) {
                n = r->content_length - r->len;
            }
            if (!body_add(r, data + i, n)) {
                return false;
            }
            i += n;
            if (r->content_length >= 0 && r->len >= r->content_length) {
                r->state = S_END;
                return false;
            }
            continue;
        }
        if (r->state == S_CHUNK_DATA) {
            int n = len - i < r->chunk_left ? len - i : r->chunk_left;
            if (!body_add(r, data + i, n)) {
                return false;
            }
            i += n;
            r->chunk_left -= n;
            if (r->chunk_left == 0) {
                r->state = S_CHUNK_CRLF;
            }
            continue;
        }
        char c = data[i++];
        if (c == '\n') {
            if (r->line_n > 0 && r->line[r->line_n - 1] == '\r') {
                r->line_n--;
            }
            r->line[r->line_n] = '\0';
            r->line_n = 0;
            if (!line_done(r)) {
                return false;
            }
        } else if (r->line_n < (int)sizeof(r->line) - 1) {
            r->line[r->line_n++] = c;
        } /* longer header lines are cut: none we read is that long */
    }
    return r->state != S_END;
}

void http_feed_end(http_t *r)
{
    if (r->state == S_END) {
        return;
    }
    if (r->state == S_BODY && r->content_length < 0) {
        r->state = S_END; /* ended by closing: complete */
        return;
    }
    fail(r, r->state == S_STATUS && r->line_n == 0 && r->status == 0 ? HAL_NET_E_CLOSED
                                                                     : HTTP_E_PROTO);
}

/* ---- The connection ---- */

static void finish(http_t *r)
{
    if (r->h >= 0) {
        hal_net_close(r->h);
        r->h = -1;
    }
    r->phase = HTTP_DONE;
}

static bool start(http_t *r, const char *url)
{
    bool tls;
    uint16_t port;
    char host[HTTP_HOST_MAX + 1];
    if (!http_parse_url(url, &tls, host, sizeof(host), &port, r->path, sizeof(r->path)) ||
        (r->https_only && (!tls || port != 443))) {
        r->err = HTTP_E_URL;
        r->phase = HTTP_DONE;
        return false;
    }
    if (strcmp(host, r->host) != 0) {
        r->headers = r->redirects ? NULL : r->headers; /* the caller's: same host only */
        snprintf(r->host, sizeof(r->host), "%s", host);
    }
    r->tls = tls;
    r->port = port;
    http_reset_answer(r, r->body, r->cap);
    r->started = hal_time_ms();
    int h = hal_net_open(r->host, port, (tls ? HAL_NET_TLS : 0) | r->net_flags);
    if (h < 0) {
        r->err = h;
        r->phase = HTTP_DONE;
        return false;
    }
    r->h = h;
    r->phase = HTTP_RUNNING;
    return true;
}

bool http_get(http_t *r, const char *url, const char *accept, const char *if_modified, char *body,
              int cap)
{
    memset(r, 0, sizeof(*r));
    snprintf(r->if_modified, sizeof(r->if_modified), "%s", if_modified ? if_modified : "");
    r->h = -1;
    r->body = body;
    r->cap = cap;
    r->max_redirects = 2;
    r->https_only = true;
    snprintf(r->accept, sizeof(r->accept), "%s", accept ? accept : "");
    return start(r, url);
}

bool http_request(http_t *r, const char *url, const http_opts_t *o)
{
    memset(r, 0, sizeof(*r));
    r->h = -1;
    snprintf(r->method, sizeof(r->method), "%s", o->method ? o->method : "GET");
    r->head = !strcmp(r->method, "HEAD");
    r->headers = o->headers;
    r->send_body = o->body;
    r->send_len = o->body ? o->body_len : 0;
    r->req = o->req_buf;
    r->req_cap = o->req_cap;
    r->body = o->buf;
    r->cap = o->cap;
    r->limit = o->limit;
    r->max_redirects = o->max_redirects;
    r->gzip = o->gzip;
    r->net_flags = o->net_flags;
    r->ctx = o->ctx;
    r->on_header = o->on_header;
    r->cookies = o->cookies;
    r->grow = o->grow;
    r->sink = o->sink;
    if (!r->req || r->req_cap < 256) {
        r->err = HTTP_E_URL;
        r->phase = HTTP_DONE;
        return false;
    }
    return start(r, url);
}

/* Writes what the connection takes of the request's text, then its body. */
static void pump(http_t *r)
{
    while (r->phase == HTTP_RUNNING && r->sent < r->req_len + r->send_len) {
        const char *p;
        int left;
        if (r->sent < r->req_len) {
            p = r->req + r->sent;
            left = r->req_len - r->sent;
        } else {
            p = (const char *)r->send_body + (r->sent - r->req_len);
            left = r->send_len - (r->sent - r->req_len);
        }
        int n = hal_net_write(r->h, p, left);
        if (n < 0) {
            r->err = HAL_NET_E_CLOSED;
            finish(r);
            return;
        }
        r->sent += n;
        if (n < left) {
            return; /* the rest after HAL_NET_EV_SENT */
        }
    }
}

static void send_request(http_t *r)
{
    if (r->req) {
        r->req_len = http_request_text(r, r->req, r->req_cap);
        r->sent = 0;
        if (r->req_len == 0) {
            r->err = HTTP_E_URL;
            finish(r);
            return;
        }
        pump(r);
        return;
    }
    char req[HTTP_PATH_MAX + HTTP_HOST_MAX + 300];
    int n = http_request_text(r, req, sizeof(req));
    if (n == 0 || hal_net_write(r->h, req, n) != n) { /* fits the send buffer at once */
        r->err = n == 0 ? HTTP_E_URL : HAL_NET_E_CLOSED;
        finish(r);
    }
}

/* A redirect: the same request to its Location. True if it was one and goes on. */
static bool redirect(http_t *r)
{
    int s = r->status;
    if (!(s == 301 || s == 302 || s == 303 || s == 307 || s == 308) || !r->location[0] ||
        r->max_redirects <= 0) {
        return false;
    }
    hal_net_close(r->h);
    r->h = -1;
    if (++r->redirects > r->max_redirects) {
        r->err = HTTP_E_REDIRECTS;
        r->phase = HTTP_DONE;
        return true;
    }
    char url[HTTP_URL_MAX];
    if (!http_resolve(r, r->location, url, sizeof(url))) {
        r->err = HTTP_E_URL;
        r->phase = HTTP_DONE;
        return true;
    }
    if (s == 303 || ((s == 301 || s == 302) && !strcmp(r->method, "POST"))) {
        if (!r->head) {
            strcpy(r->method, "GET");
        }
        r->send_body = NULL;
        r->send_len = 0;
    }
    LOG_I(TAG, "redirected to %s", url);
    int keep = r->redirects;
    start(r, url);
    r->redirects = keep;
    return true;
}

static void read_all(http_t *r)
{
    char buf[1024];
    int n;
    while (r->phase == HTTP_RUNNING && (n = hal_net_read(r->h, buf, sizeof(buf))) > 0) {
        r->started = hal_time_ms(); /* the timeout counts silence */
        if (!http_feed(r, buf, n)) {
            if (!(r->err == 0 && redirect(r))) {
                finish(r);
            }
            return;
        }
    }
}

bool http_handle(http_t *r, const evt_t *e)
{
    if (e->type != EVT_NET || r->phase != HTTP_RUNNING || HAL_NET_HANDLE(e->ctl.id) != r->h) {
        return false;
    }
    switch (HAL_NET_EV(e->ctl.id)) {
    case HAL_NET_EV_OPEN:
        if (e->ctl.value != HAL_NET_OK) {
            r->err = e->ctl.value;
            finish(r);
        } else {
            send_request(r);
        }
        break;
    case HAL_NET_EV_DATA:
        read_all(r);
        break;
    case HAL_NET_EV_SENT:
        r->started = hal_time_ms();
        pump(r);
        break;
    case HAL_NET_EV_CLOSED:
        read_all(r);
        if (r->phase == HTTP_RUNNING) {
            http_feed_end(r);
            if (r->err && e->ctl.value < 0 && r->err == HAL_NET_E_CLOSED) {
                r->err = e->ctl.value;
            }
            if (!(r->err == 0 && redirect(r))) {
                finish(r);
            }
        }
        break;
    default:
        break;
    }
    return true;
}

void http_tick(http_t *r)
{
    if (r->phase == HTTP_RUNNING && hal_time_ms() - r->started >= HTTP_TIMEOUT_MS) {
        LOG_W(TAG, "%s: no answer", r->host);
        r->err = HTTP_E_TIMEOUT;
        finish(r);
    }
}

int32_t http_wait_ms(const http_t *r)
{
    if (r->phase != HTTP_RUNNING) {
        return -1;
    }
    uint64_t gone = hal_time_ms() - r->started;
    return gone >= HTTP_TIMEOUT_MS ? 0 : (int32_t)(HTTP_TIMEOUT_MS - gone);
}

bool http_done(const http_t *r)
{
    return r->phase == HTTP_DONE;
}

void http_cancel(http_t *r)
{
    if (r->phase == HTTP_RUNNING) {
        finish(r);
    }
    r->phase = HTTP_IDLE;
}
