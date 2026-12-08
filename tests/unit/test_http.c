/* test_http.c — the HTTPS client's parser (os/http.c): bodies by Content-Length, chunked
 * and ended by closing, fed whole and a byte at a time; 304; redirects' Location; broken
 * answers; a body too big; dates, addresses and the request's text. */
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

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_bodies();
    test_other_answers();
    test_helpers();
    TEST_MAIN_END();
}
