/* test_http.c — the HTTPS client's parser (os/http.c): bodies by Content-Length, chunked
 * and ended by closing, fed whole and a byte at a time; 304; redirects' Location; broken
 * answers; a body too big; dates, addresses and the request's text. Card apps' requests
 * (2026-12-09): http:// and ports, relative redirects, methods, the caller's headers and
 * cookies, HEAD, header hooks, a body buffer that grows up to a limit. */
#include <stdio.h>
#include <string.h>

#include "os/http.h"
#include "test.h"
#include "test_data.h"

static char g_body[256];

/* Feeds an answer in pieces of `step` bytes (0: all at once). */
static http_t parse(const char *text, int step, bool closed)
{
    http_t r;
    memset(&r, 0, sizeof(r));
    http_reset_answer(&r, g_body, sizeof(g_body));
    int n = (int)strlen(text);
    if (step <= 0) {
        step = n;
    }
    for (int i = 0; i < n; i += step) {
        if (!http_feed(&r, text + i, i + step <= n ? step : n - i)) {
            break;
        }
    }
    if (closed) {
        http_feed_end(&r);
    }
    return r;
}

static void test_bodies(void)
{
    static const char plain[] = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                "Content-Length: 11\r\n"
                                "Last-Modified: Tue, 08 Dec 2026 03:34:04 GMT\r\n"
                                "Expires: Tue, 08 Dec 2026 04:04:46 GMT\r\n\r\n{\"a\":12345}";
    for (int step = 0; step <= 3; step++) {
        http_t r = parse(plain, step, false);
        CHECK_EQ(r.err, 0);
        CHECK_EQ(r.status, 200);
        CHECK(!strcmp(g_body, "{\"a\":12345}"));
        CHECK_EQ(r.len, 11);
        CHECK(!strcmp(r.last_modified, "Tue, 08 Dec 2026 03:34:04 GMT"));
        CHECK_EQ((long long)r.expires, 1796702686LL);
    }

    /* Chunked, sizes in hex with an extension, a trailer; and bare LF line ends. */
    static const char chunked[] = "HTTP/1.1 200 OK\r\ntransfer-encoding: chunked\r\n\r\n"
                                  "5\r\nHello\r\nb;ext=1\r\n, world! 12\r\n0\r\nX-T: 1\r\n\r\n";
    for (int step = 0; step <= 2; step++) {
        http_t r = parse(chunked, step, false);
        CHECK_EQ(r.err, 0);
        CHECK(!strcmp(g_body, "Hello, world! 12"));
    }
    http_t r = parse("HTTP/1.1 200 OK\nContent-Length: 2\n\nok", 1, false);
    CHECK_EQ(r.err, 0);
    CHECK(!strcmp(g_body, "ok"));

    /* No length: the body ends when the server closes. */
    r = parse("HTTP/1.0 200 OK\r\n\r\nuntil the end", 4, true);
    CHECK_EQ(r.err, 0);
    CHECK(!strcmp(g_body, "until the end"));

    /* A 100 Continue first. */
    r = parse("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\nx", 0,
              false);
    CHECK_EQ(r.status, 200);
    CHECK(!strcmp(g_body, "x"));
}

static void test_other_answers(void)
{
    http_t r = parse("HTTP/1.1 304 Not Modified\r\nExpires: Tue, 08 Dec 2026 04:04:46 GMT\r\n\r\n",
                     0, false);
    CHECK_EQ(r.err, 0);
    CHECK_EQ(r.status, 304);
    CHECK_EQ(r.len, 0);
    r = parse("HTTP/1.1 301 Moved\r\nLocation: https://api.example.org/points/1,2\r\n"
              "Content-Length: 0\r\n\r\n",
              0, false);
    CHECK_EQ(r.status, 301);
    CHECK(!strcmp(r.location, "https://api.example.org/points/1,2"));
    r = parse("HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nnot found", 0, false);
    CHECK_EQ(r.status, 404);
    CHECK(!strcmp(g_body, "not found"));

    /* Broken ones */
    r = parse("SSH-2.0-OpenSSH\r\n", 0, true);
    CHECK_EQ(r.err, HTTP_E_PROTO);
    r = parse("HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nshort", 0, true);
    CHECK_EQ(r.err, HTTP_E_PROTO); /* closed before its length */
    r = parse("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n", 0, false);
    CHECK_EQ(r.err, HTTP_E_PROTO);
    r = parse("", 0, true);
    CHECK(r.err != 0);
    char big[400];
    snprintf(big, sizeof(big), "HTTP/1.1 200 OK\r\nContent-Length: 300\r\n\r\n%300s", "x");
    r = parse(big, 0, false);
    CHECK_EQ(r.err, HTTP_E_TOO_BIG);
}

static void test_helpers(void)
{
    char host[65], path[64];
    CHECK(http_split_url("https://api.met.no/weatherapi/x?lat=1&lon=2", host, sizeof(host), path,
                         sizeof(path)));
    CHECK(!strcmp(host, "api.met.no"));
    CHECK(!strcmp(path, "/weatherapi/x?lat=1&lon=2"));
    CHECK(http_split_url("https://example.org", host, sizeof(host), path, sizeof(path)));
    CHECK(!strcmp(path, "/"));
    CHECK(!http_split_url("http://example.org/", host, sizeof(host), path, sizeof(path)));
    CHECK(!http_split_url("https://user@example.org/", host, sizeof(host), path, sizeof(path)));
    CHECK(!http_split_url("https://example.org:8443/", host, sizeof(host), path, sizeof(path)));
    CHECK(!http_split_url(
        "https://example.org/a-path-that-is-far-too-long-for-the-small-64-byte-buffer-given-here",
        host, sizeof(host), path, sizeof(path)));

    CHECK_EQ((long long)http_parse_date("Sun, 06 Nov 1994 08:49:37 GMT"), 784111777LL);
    CHECK_EQ((long long)http_parse_date("Sunday, 06-Nov-94 08:49:37 GMT"), 0LL);
    CHECK_EQ((long long)http_parse_date("Sun, 06 Nov 1994 08:49:37 CET"), 0LL);
    CHECK_EQ((long long)http_parse_date(""), 0LL);

    http_t r;
    memset(&r, 0, sizeof(r));
    strcpy(r.host, "api.weather.gov");
    strcpy(r.path, "/points/40.7128,-74.006");
    strcpy(r.accept, "application/geo+json");
    char req[512];
    int n = http_request_text(&r, req, sizeof(req));
    CHECK(n > 0);
    CHECK(!strncmp(req, "GET /points/40.7128,-74.006 HTTP/1.1\r\nHost: api.weather.gov\r\n", 59));
    CHECK(strstr(req, "\r\nUser-Agent: Almanac/") != NULL);
    CHECK(strstr(req, "\r\nAccept: application/geo+json\r\n") != NULL);
    CHECK(strstr(req, "If-Modified-Since") == NULL);
    CHECK(!strcmp(req + n - 4, "\r\n\r\n"));
    strcpy(r.if_modified, "Tue, 08 Dec 2026 03:34:04 GMT");
    n = http_request_text(&r, req, sizeof(req));
    CHECK(strstr(req, "\r\nIf-Modified-Since: Tue, 08 Dec 2026 03:34:04 GMT\r\n\r\n") != NULL);
    CHECK_EQ(http_request_text(&r, req, 40), 0);
}

static int g_starts, g_headers;
static char g_seen[256];

static void on_header(void *ctx, const http_t *r, const char *name, const char *value)
{
    if (!name) {
        g_starts++;
        return;
    }
    g_headers++;
    if (!strcmp(name, "Set-Cookie")) {
        snprintf(g_seen, sizeof(g_seen), "%s", value);
    }
}

static int cookies(void *ctx, const http_t *r, char *out, int cap)
{
    return snprintf(out, (size_t)cap, "a=1; b=2");
}

static char g_grown[64];
static char *grow(void *ctx, char *old, int len, int need, int *cap)
{
    if (need > (int)sizeof(g_grown)) {
        return NULL;
    }
    memmove(g_grown, old, (size_t)len);
    *cap = sizeof(g_grown);
    return g_grown;
}

static void test_card_apps(void)
{
    bool tls;
    uint16_t port;
    char host[65], path[128];
    CHECK(http_parse_url("http://Example.ORG:8080/a/b?q=1#top", &tls, host, sizeof(host), &port,
                         path, sizeof(path)));
    CHECK(!tls && port == 8080 && !strcmp(host, "example.org") && !strcmp(path, "/a/b?q=1"));
    CHECK(
        http_parse_url("https://example.org", &tls, host, sizeof(host), &port, path, sizeof(path)));
    CHECK(tls && port == 443 && !strcmp(path, "/"));
    CHECK(http_parse_url("http://example.org?x", &tls, host, sizeof(host), &port, path,
                         sizeof(path)));
    CHECK(port == 80 && !strcmp(path, "/?x"));
    CHECK(
        !http_parse_url("ftp://example.org/", &tls, host, sizeof(host), &port, path, sizeof(path)));
    CHECK(!http_parse_url("http://example.org:0/", &tls, host, sizeof(host), &port, path,
                          sizeof(path)));
    CHECK(!http_parse_url("http://example.org:99999/", &tls, host, sizeof(host), &port, path,
                          sizeof(path)));
    CHECK(!http_parse_url("http://example.org:/", &tls, host, sizeof(host), &port, path,
                          sizeof(path)));
    CHECK(!http_parse_url("http://a b.org/", &tls, host, sizeof(host), &port, path, sizeof(path)));
    CHECK(!http_parse_url("http://example.org/a\nHost: x", &tls, host, sizeof(host), &port, path,
                          sizeof(path)));
    CHECK(!http_parse_url("http://u:p@example.org/", &tls, host, sizeof(host), &port, path,
                          sizeof(path)));
    CHECK(!http_parse_url("http:///x", &tls, host, sizeof(host), &port, path, sizeof(path)));

    static http_t r;
    memset(&r, 0, sizeof(r));
    r.tls = false;
    r.port = 8080;
    strcpy(r.host, "example.org");
    strcpy(r.path, "/docs/guide/page.html?x=1");
    char url[256];
    http_url(&r, url, sizeof(url));
    CHECK(!strcmp(url, "http://example.org:8080/docs/guide/page.html?x=1"));
    CHECK(http_resolve(&r, "next.html", url, sizeof(url)));
    CHECK(!strcmp(url, "http://example.org:8080/docs/guide/next.html"));
    CHECK(http_resolve(&r, "/top", url, sizeof(url)));
    CHECK(!strcmp(url, "http://example.org:8080/top"));
    CHECK(http_resolve(&r, "//cdn.example.net/f", url, sizeof(url)));
    CHECK(!strcmp(url, "http://cdn.example.net/f"));
    CHECK(http_resolve(&r, "HTTPS://secure.example.org/", url, sizeof(url)));
    CHECK(!strcmp(url, "HTTPS://secure.example.org/"));
    CHECK(!http_resolve(&r, "next.html", url, 20));

    /* A POST with the caller's headers (theirs win over ours), cookies and a body */
    strcpy(r.method, "POST");
    r.headers = "Accept: text/plain\r\nX-Key: k1\r\n";
    r.send_body = "a=b";
    r.send_len = 3;
    r.gzip = true;
    r.cookies = cookies;
    char req[512];
    int n = http_request_text(&r, req, sizeof(req));
    CHECK(n > 0);
    static const char top[] =
        "POST /docs/guide/page.html?x=1 HTTP/1.1\r\nHost: example.org:8080\r\n";
    CHECK(!strncmp(req, top, sizeof(top) - 1));
    CHECK(strstr(req, "Accept: */*") == NULL);
    CHECK(strstr(req, "\r\nAccept: text/plain\r\nX-Key: k1\r\n\r\n") != NULL);
    CHECK(strstr(req, "\r\nAccept-Encoding: gzip\r\n") != NULL);
    CHECK(strstr(req, "\r\nCookie: a=1; b=2\r\n") != NULL);
    CHECK(strstr(req, "\r\nContent-Length: 3\r\n") != NULL);
    CHECK_EQ(http_request_text(&r, req, 100), 0);
    r.port = 80; /* the standard port is not named */
    strcpy(r.method, "DELETE");
    r.send_body = NULL;
    r.send_len = 0;
    n = http_request_text(&r, req, sizeof(req));
    CHECK(strstr(req, "Host: example.org\r\n") != NULL);
    CHECK(strstr(req, "Content-Length") == NULL);
    snprintf(r.method, sizeof(r.method), "%s", "MKCALENDAR"); /* WebDAV's long names */
    n = http_request_text(&r, req, sizeof(req));
    CHECK(!strncmp(req, "MKCALENDAR /docs/", 17));

    /* HEAD: the headers only, though they name a length */
    memset(&r, 0, sizeof(r));
    r.head = true;
    r.on_header = on_header;
    http_reset_answer(&r, g_body, sizeof(g_body));
    static const char head[] = "HTTP/1.1 200 OK\r\nContent-Length: 5000\r\n"
                               "Content-Type: text/html; charset=utf-8\r\n"
                               "Content-Encoding: gzip\r\nSet-Cookie: s=1; Path=/\r\n\r\n";
    CHECK(!http_feed(&r, head, (int)strlen(head)));
    CHECK(r.err == 0 && r.status == 200 && r.len == 0);
    CHECK(!strcmp(r.content_type, "text/html; charset=utf-8"));
    CHECK(!strcmp(r.content_encoding, "gzip"));
    CHECK_EQ(g_starts, 1);
    CHECK_EQ(g_headers, 4);
    CHECK(!strcmp(g_seen, "s=1; Path=/"));

    /* A body that outgrows its buffer: grown, then stopped by the limit */
    static const char body[] = "HTTP/1.1 200 OK\r\nContent-Length: 40\r\n\r\n"
                               "0123456789012345678901234567890123456789";
    char small[8];
    memset(&r, 0, sizeof(r));
    r.grow = grow;
    http_reset_answer(&r, small, sizeof(small));
    CHECK(!http_feed(&r, body, (int)strlen(body)));
    CHECK(r.err == 0 && r.len == 40 && r.body == g_grown);
    memset(&r, 0, sizeof(r));
    r.grow = grow;
    r.limit = 30;
    http_reset_answer(&r, small, sizeof(small));
    http_feed(&r, body, (int)strlen(body));
    CHECK_EQ(r.err, HTTP_E_TOO_BIG);
    memset(&r, 0, sizeof(r));
    r.grow = grow; /* the grower gives up */
    http_reset_answer(&r, small, sizeof(small));
    static const char huge[] = "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n"
                               "0123456789012345678901234567890123456789"
                               "0123456789012345678901234567890123456789";
    http_feed(&r, huge, (int)strlen(huge));
    CHECK_EQ(r.err, HTTP_E_MEM);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_bodies();
    test_other_answers();
    test_helpers();
    test_card_apps();
    TEST_MAIN_END();
}
