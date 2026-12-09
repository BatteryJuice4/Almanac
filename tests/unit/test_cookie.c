/* test_cookie.c — card apps' cookie jars (os/cookie.c) and gzip bodies (os/gzip.c):
 * domains, paths, Secure, Max-Age and Expires, replacing and deleting, the order sent,
 * saving and loading; a gzip member made by Python's gzip module, a named one, damaged
 * ones and one stopped for being too big; the rules for an app's request headers
 * (os/appnet.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/appnet.h"
#include "os/cookie.h"
#include "os/gzip.h"
#include "test.h"

static const unsigned char GZ_SQUEEZED[68] = {
    0x1F, 0x8B, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xFF, 0x0B, 0x2E, 0x2C, 0x4D,
    0x4D, 0xAD, 0x4A, 0x4D, 0x51, 0x28, 0x49, 0xAD, 0x28, 0x51, 0x48, 0x2B, 0xCA, 0xCF,
    0x55, 0x28, 0xC9, 0x48, 0x55, 0x48, 0x4B, 0xCC, 0x4E, 0x55, 0x28, 0x4F, 0x4D, 0x52,
    0x28, 0x4E, 0x2D, 0x2A, 0x4B, 0x2D, 0xD2, 0x53, 0x08, 0x1E, 0x55, 0x37, 0xAA, 0x6E,
    0x04, 0xAA, 0x03, 0x00, 0x88, 0xFB, 0xE1, 0x31, 0x20, 0x03, 0x00, 0x00,
};
static const unsigned char GZ_NAMED[43] = {
    0x1F, 0x8B, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x02, 0xFF, 0x70, 0x61, 0x67, 0x65, 0x2E,
    0x74, 0x78, 0x74, 0x00, 0xF3, 0x4B, 0xCC, 0x4D, 0x4D, 0x51, 0xC8, 0x4D, 0xCD, 0x4D, 0x4A,
    0x2D, 0xD2, 0xE3, 0x02, 0x00, 0xE4, 0x1C, 0xD8, 0x30, 0x0E, 0x00, 0x00, 0x00,
};

static cookie_jar_t g_jar;
#define NOW 1796000000LL

static const char *hdr(bool tls, const char *host, const char *path)
{
    static char out[512];
    cookie_header(&g_jar, tls, host, path, NOW, out, sizeof(out));
    return out;
}

static void test_cookies(void)
{
    cookie_jar_t *j = &g_jar;
    cookie_clear(j);
    CHECK(cookie_set(j, true, "www.example.org", "/shop/cart?x=1", "id=42", NOW));
    CHECK(!j->changed); /* a session cookie */
    CHECK(!strcmp(j->c[0].path, "/shop"));
    CHECK(j->c[0].host_only);
    CHECK(!strcmp(hdr(true, "www.example.org", "/shop/cart"), "id=42"));
    CHECK(!strcmp(hdr(true, "www.example.org", "/shop"), "id=42"));
    CHECK(!strcmp(hdr(true, "www.example.org", "/shopping"), ""));
    CHECK(!strcmp(hdr(true, "a.www.example.org", "/shop/"), "")); /* host only */

    CHECK(cookie_set(j, true, "www.example.org", "/",
                     "lang=en; Domain=.example.org; Path=/; "
                     "Max-Age=3600",
                     NOW));
    CHECK(j->changed);
    CHECK(!strcmp(hdr(false, "news.example.org", "/a"), "lang=en"));
    CHECK(!strcmp(hdr(true, "www.example.org", "/shop/x"), "id=42; lang=en")); /* longer first */
    CHECK(!strcmp(hdr(true, "example.org.evil.test", "/"), ""));

    /* Refused: another domain, a dotless domain, Secure over http, no name */
    CHECK(!cookie_set(j, true, "www.example.org", "/", "x=1; Domain=other.org", NOW));
    CHECK(!cookie_set(j, true, "www.example.org", "/", "x=1; Domain=org", NOW));
    CHECK(!cookie_set(j, false, "www.example.org", "/", "x=1; Secure", NOW));
    CHECK(!cookie_set(j, true, "www.example.org", "/", "=1", NOW));
    CHECK(!cookie_set(j, true, "www.example.org", "/", "novalue", NOW));
    CHECK_EQ(j->n, 2);

    /* Secure goes over https only */
    CHECK(cookie_set(j, true, "www.example.org", "/", "tok=s3; Secure; HttpOnly; Path=/", NOW));
    CHECK(strstr(hdr(true, "www.example.org", "/"), "tok=s3") != NULL);
    CHECK(strstr(hdr(false, "www.example.org", "/"), "tok=s3") == NULL);

    /* Replaced, then deleted by Max-Age=0 and by a past Expires */
    CHECK(cookie_set(j, true, "www.example.org", "/",
                     "lang=fr; Domain=example.org; Path=/; "
                     "Max-Age=60",
                     NOW));
    CHECK_EQ(j->n, 3);
    CHECK(strstr(hdr(true, "www.example.org", "/"), "lang=fr") != NULL);
    CHECK(cookie_set(j, true, "www.example.org", "/", "lang=; Domain=example.org; Max-Age=0", NOW));
    CHECK_EQ(j->n, 2);
    CHECK(cookie_set(j, true, "www.example.org", "/",
                     "tok=; Path=/; Secure; "
                     "Expires=Thu, 01 Jan 1970 00:00:00 GMT",
                     NOW));
    CHECK_EQ(j->n, 1);
    /* Expired cookies are not sent */
    CHECK(cookie_set(j, true, "www.example.org", "/", "soon=1; Path=/; Max-Age=10", NOW));
    char out[64];
    CHECK_EQ(cookie_header(j, true, "www.example.org", "/", NOW + 11, out, sizeof(out)), 0);

    /* The old Expires form */
    CHECK(cookie_set(j, true, "www.example.org", "/",
                     "old=1; Path=/; "
                     "Expires=Wed, 09-Jun-2027 10:18:14 GMT",
                     NOW));
    CHECK_EQ((long long)j->c[j->n - 1].expires, 1812536294LL);

    /* Saving keeps what outlives the app; loading brings it back */
    char saved[1024];
    int n = cookie_save(j, NOW, saved, sizeof(saved));
    CHECK(n > 0);
    CHECK(strstr(saved, "id\t42") == NULL); /* a session cookie */
    CHECK(strstr(saved, "soon\t1") != NULL);
    CHECK(strstr(saved, "old\t1") != NULL);
    cookie_jar_t k;
    memset(&k, 0, sizeof(k));
    cookie_load(&k, saved, NOW);
    CHECK_EQ(k.n, 2);
    CHECK(!k.changed);
    memset(&k, 0, sizeof(k));
    cookie_load(&k, saved, NOW + 20); /* "soon" has gone */
    CHECK_EQ(k.n, 1);
    cookie_load(&k, "garbage\nmore\tgarbage\n\n", NOW);
    CHECK_EQ(k.n, 1);

    /* A full jar drops the oldest */
    cookie_clear(j);
    for (int i = 0; i < COOKIE_MAX + 3; i++) {
        char c[32];
        snprintf(c, sizeof(c), "c%d=%d", i, i);
        CHECK(cookie_set(j, false, "h.test", "/", c, NOW));
    }
    CHECK_EQ(j->n, COOKIE_MAX);
    CHECK(!strcmp(j->c[0].name, "c3"));
    /* What does not fit the header is left out, never cut */
    n = cookie_header(j, false, "h.test", "/", NOW, out, 20);
    CHECK(n > 0 && n < 20);
    CHECK(out[n - 1] != ';');
}

typedef struct {
    char buf[1024];
    int n, max;
} sink_t;

static int sink(void *ctx, const uint8_t *d, int n)
{
    sink_t *s = ctx;
    if (s->n + n > s->max) {
        return -1;
    }
    memcpy(s->buf + s->n, d, (size_t)n);
    s->n += n;
    return 0;
}

static inflate_t g_z;

static void test_gzip(void)
{
    sink_t s = {.max = 1000};
    CHECK_EQ(gzip_unpack(GZ_SQUEEZED, sizeof(GZ_SQUEEZED), &g_z, sink, &s), GZIP_OK);
    CHECK_EQ(s.n, 800);
    CHECK(!strncmp(s.buf, "Squeezed text from the fake web server. Squeezed", 48));
    s.n = 0;
    CHECK_EQ(gzip_unpack(GZ_NAMED, sizeof(GZ_NAMED), &g_z, sink, &s), GZIP_OK);
    CHECK(s.n == 14 && !memcmp(s.buf, "Named member.\n", 14));

    unsigned char bad[sizeof(GZ_SQUEEZED)];
    memcpy(bad, GZ_SQUEEZED, sizeof(bad));
    bad[sizeof(bad) - 6] ^= 1; /* the CRC */
    s.n = 0;
    CHECK_EQ(gzip_unpack(bad, sizeof(bad), &g_z, sink, &s), GZIP_EFORMAT);
    CHECK_EQ(gzip_unpack((const uint8_t *)"plain text, not gzip at all", 27, &g_z, sink, &s),
             GZIP_EFORMAT);
    CHECK_EQ(gzip_unpack(GZ_SQUEEZED, 12, &g_z, sink, &s), GZIP_EFORMAT);
    s.n = 0;
    s.max = 100;
    CHECK_EQ(gzip_unpack(GZ_SQUEEZED, sizeof(GZ_SQUEEZED), &g_z, sink, &s), GZIP_ESTOP);
}

static void test_headers(void)
{
    char out[128];
    CHECK_EQ(appnet_headers("Accept: text/xml\nX-Key: k1", out, sizeof(out)), 29);
    CHECK(!strcmp(out, "Accept: text/xml\r\nX-Key: k1\r\n"));
    CHECK_EQ(appnet_headers("A: 1\r\n\r\nB: 2\r\n", out, sizeof(out)), 12);
    CHECK_EQ(appnet_headers("", out, sizeof(out)), 0);
    CHECK_EQ(appnet_headers("no colon", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers(": empty name", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers("Bad Name: x", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers("X: a\rInjected: b", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers("host: evil.test", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers("Content-Length: 5", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers("Cookie: a=1", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers("Transfer-Encoding: chunked", out, sizeof(out)), -1);
    CHECK_EQ(appnet_headers("X-Long: 0123456789012345678901234567890123456789", out, 20), -1);
}

int main(void)
{
    test_cookies();
    test_gzip();
    test_headers();
    TEST_MAIN_END();
}
