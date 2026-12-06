/* test_qr.c — scanned codes (os/qr.h, docs/qr.md): classifying, WIFI:, MECARD: to vCard,
 * the ALMANAC: header and its fields, joining PART codes, and hostile input.
 *
 * In the test strings '|' stands for a backslash (the codes' escape character), so they
 * read as the codes do: B("P:se|;cr||et") is P:se\;cr\\et. */
#include <string.h>

#include "os/qr.h"
#include "test.h"

#define K(s) qr_classify((s), (int)strlen(s))
#define STREQ(a, b) CHECK(!strcmp((a), (b)))

/* The string with each '|' turned into a backslash (a few buffers in turn). */
static const char *B(const char *s)
{
    static char bufs[4][512];
    static int next;
    char *b = bufs[next++ % 4];
    int i = 0;
    for (; s[i] && i < 511; i++)
        b[i] = s[i] == '|' ? (char)92 : s[i];
    b[i] = '\0';
    return b;
}

static void test_classify(void)
{
    CHECK_EQ(K("WIFI:S:x;;"), QR_WIFI);
    CHECK_EQ(K("wifi:S:x;;"), QR_WIFI);
    CHECK_EQ(K("MECARD:N:A;;"), QR_MECARD);
    CHECK_EQ(K("BEGIN:VCARD\r\nVERSION:3.0"), QR_VCARD);
    CHECK_EQ(K("BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\n"), QR_EVENT);
    CHECK_EQ(K("BEGIN:VCALENDAR\r\nBEGIN:VTODO\r\n"), QR_TODO);
    CHECK_EQ(K("BEGIN:VEVENT\r\n"), QR_EVENT);
    CHECK_EQ(K("BEGIN:VTODO\r\n"), QR_TODO);
    CHECK_EQ(K("https://example.org/x"), QR_LINK);
    CHECK_EQ(K("HTTP://EXAMPLE.ORG"), QR_LINK);
    CHECK_EQ(K("tel:+441234"), QR_DETAIL);
    CHECK_EQ(K("mailto:a@b.c"), QR_DETAIL);
    CHECK_EQ(K("SMSTO:123:hi"), QR_DETAIL);
    CHECK_EQ(K("geo:51.5,-0.1"), QR_DETAIL);
    CHECK_EQ(K("ALMANAC:1;OPEN=memo"), QR_ALMANAC);
    CHECK_EQ(K("  \r\nWIFI:S:x;;"), QR_WIFI); /* leading space */
    CHECK_EQ(K("Hello there"), QR_TEXT);
    CHECK_EQ(K(""), QR_TEXT);
    CHECK_EQ(K("WIFI"), QR_TEXT);
}

static void test_wifi(void)
{
    qr_wifi_t w;
    const char *a = B("WIFI:T:WPA;S:HomeNet;P:se|;cr||et;H:true;;");
    CHECK(qr_parse_wifi(a, (int)strlen(a), &w));
    STREQ(w.ssid, "HomeNet");
    STREQ(w.pass, B("se;cr|et"));
    STREQ(w.sec, "WPA");
    CHECK(w.hidden);
    const char *b = B("WIFI:S:Cafe |: Free;;"); /* open, no T */
    CHECK(qr_parse_wifi(b, (int)strlen(b), &w));
    STREQ(w.ssid, "Cafe : Free");
    STREQ(w.sec, "nopass");
    CHECK(!w.hidden && !w.pass[0]);
    const char *c = "WIFI:P:x;S:Late;T:SAE"; /* any order, no ";;" */
    CHECK(qr_parse_wifi(c, (int)strlen(c), &w));
    STREQ(w.ssid, "Late");
    STREQ(w.sec, "SAE");
    const char *d = "WIFI:T:WPA;P:nossid;;";
    CHECK(!qr_parse_wifi(d, (int)strlen(d), &w));
    char longname[200] = "WIFI:S:";
    memset(longname + 7, 'x', 40); /* a name over 32 bytes */
    strcpy(longname + 47, ";;");
    CHECK(!qr_parse_wifi(longname, (int)strlen(longname), &w));
    CHECK(!qr_parse_wifi("WIFI:S:cut", 7, &w)); /* the length is honoured: no name */
    CHECK(qr_parse_wifi("WIFI:S:cut", 9, &w) && !strcmp(w.ssid, "cu"));
    CHECK(!qr_parse_wifi("MECARD:N:x;;", 12, &w));
    const char *e = B("WIFI:S:x;P:trailing|"); /* an escape at the very end */
    CHECK(qr_parse_wifi(e, (int)strlen(e), &w) && !strcmp(w.pass, "trailing"));
}

static void test_mecard(void)
{
    char v[512];
    const char *m = B("MECARD:N:Lovelace,Ada;TEL:+441234;EMAIL:ada@example.org;NOTE:Count|; maths;;");
    int n = qr_mecard_to_vcard(m, (int)strlen(m), v, sizeof(v));
    CHECK(n > 0 && n == (int)strlen(v));
    CHECK(strstr(v, "BEGIN:VCARD\r\nVERSION:3.0\r\n") == v);
    CHECK(strstr(v, "N:Lovelace;Ada;;;\r\n") && strstr(v, "FN:Ada Lovelace\r\n"));
    CHECK(strstr(v, "TEL:+441234\r\n") && strstr(v, "EMAIL:ada@example.org\r\n"));
    CHECK(strstr(v, B("NOTE:Count|; maths\r\n"))); /* escaped again, as vCard wants */
    CHECK(strstr(v, "END:VCARD\r\n"));
    CHECK_EQ(qr_mecard_to_vcard("MECARD:TEL:1;;", 14, v, sizeof(v)), -1); /* no name */
    CHECK_EQ(qr_mecard_to_vcard(m, (int)strlen(m), v, 80), -1);           /* too small */
}

static void test_almanac(void)
{
    qr_alm_t a;
    const char *c = "ALMANAC:1;OPEN=memo;TITLE=Packing list\nSocks\nCharger";
    CHECK_EQ(qr_parse_almanac(c, (int)strlen(c), &a), QR_OK);
    STREQ(a.open, "memo");
    STREQ(a.title, "Packing list");
    CHECK(a.kind[0] == 0 && a.part == 1 && a.parts == 1);
    CHECK(a.body_n == 13 && !memcmp(a.body, "Socks\nCharger", 13));

    const char *e = B("ALMANAC:1;OPEN=com.example.recipes;KIND=recipe;TITLE=Soup|; hot;X-SERVES=4;NOTE=a|nb||c\r\nbody");
    CHECK_EQ(qr_parse_almanac(e, (int)strlen(e), &a), QR_OK);
    STREQ(a.open, "com.example.recipes");
    STREQ(a.kind, "recipe");
    STREQ(a.title, "Soup; hot");
    char f[32];
    CHECK_EQ(qr_alm_field(&a, "X-SERVES", f, sizeof(f)), 1);
    STREQ(f, "4");
    CHECK(qr_alm_field(&a, "NOTE", f, sizeof(f)) == 5 && !strcmp(f, B("a\nb|c")));
    CHECK_EQ(qr_alm_field(&a, "MISSING", f, sizeof(f)), -1);
    CHECK_EQ(qr_alm_field(&a, "OPE", f, sizeof(f)), -1); /* whole keys only */
    CHECK(a.body_n == 4 && !memcmp(a.body, "body", 4)); /* \r\n ends the header */

    const char *h = "ALMANAC:1;OPEN=todo"; /* no body */
    CHECK(qr_parse_almanac(h, (int)strlen(h), &a) == QR_OK && a.body_n == 0);

    CHECK_EQ(qr_parse_almanac("ALMANAC:2;OPEN=memo\nx", 21, &a), QR_ENEWER);
    CHECK_EQ(qr_parse_almanac("ALMANAC:1;TITLE=x\nx", 19, &a), QR_EBAD); /* no OPEN */
    CHECK_EQ(qr_parse_almanac("ALMANAC:;OPEN=memo", 18, &a), QR_EBAD);  /* no version */
    CHECK_EQ(qr_parse_almanac("ALMANAC:1x;OPEN=memo", 20, &a), QR_EBAD);
    CHECK_EQ(qr_parse_almanac("ALMANAC:0;OPEN=memo", 19, &a), QR_EBAD);
    const char *p = "ALMANAC:1;OPEN=memo;PART=2/3;ID=k7Qx\nb";
    CHECK(qr_parse_almanac(p, (int)strlen(p), &a) == QR_OK && a.part == 2 && a.parts == 3 &&
          !strcmp(a.id, "k7Qx"));
    const char *bad[] = {"ALMANAC:1;OPEN=memo;PART=2/3\nb",               /* no ID */
                         "ALMANAC:1;OPEN=memo;PART=4/3;ID=a\nb",          /* past the end */
                         "ALMANAC:1;OPEN=memo;PART=0/3;ID=a\nb",
                         "ALMANAC:1;OPEN=memo;PART=1/17;ID=a\nb",         /* too many */
                         "ALMANAC:1;OPEN=memo;PART=1/2x;ID=a\nb",
                         "ALMANAC:1;OPEN=memo;PART=1/2;ID=a-b\nb",        /* not alnum */
                         "ALMANAC:1;OPEN=memo;PART=1/2;ID=123456789\nb"}; /* too long */
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        if (qr_parse_almanac(bad[i], (int)strlen(bad[i]), &a) != QR_EBAD) {
            fprintf(stderr, "accepted: %s\n", bad[i]);
            g_test_failures++;
        }
    }

    static char big[QR_TEXT_MAX + 10];
    memset(big, 'x', sizeof(big));
    memcpy(big, "ALMANAC:1;OPEN=memo;TITLE=", 26);
    CHECK_EQ(qr_parse_almanac(big, (int)sizeof(big), &a), QR_EBAD); /* too long a code */
    CHECK_EQ(qr_parse_almanac(big, 1000, &a), QR_EBAD);             /* header too long */
}

static void test_join(void)
{
    static char buf[QR_JOINED_MAX], out[QR_JOINED_MAX + 1];
    qr_join_t j;
    qr_alm_t a;
    qr_join_init(&j, buf);
    const char *p2 = "ALMANAC:1;OPEN=memo;TITLE=N;PART=2/3;ID=k7\nBB";
    const char *p1 = "ALMANAC:1;OPEN=memo;TITLE=N;PART=1/3;ID=k7\nAAA";
    const char *p3 = "ALMANAC:1;OPEN=memo;TITLE=N;PART=3/3;ID=k7\nC";
    qr_parse_almanac(p2, (int)strlen(p2), &a);
    CHECK_EQ(qr_join_add(&j, &a), QR_JOIN_MORE);
    CHECK_EQ(qr_join_add(&j, &a), QR_JOIN_MORE); /* a repeat */
    CHECK_EQ(qr_join_count(&j), 1);
    qr_parse_almanac(p1, (int)strlen(p1), &a);
    CHECK_EQ(qr_join_add(&j, &a), QR_JOIN_MORE);
    qr_parse_almanac(p3, (int)strlen(p3), &a);
    CHECK_EQ(qr_join_add(&j, &a), QR_JOIN_DONE);
    CHECK_EQ(qr_join_body(&j, out, sizeof(out)), 6);
    STREQ(out, "AAABBC");
    STREQ(j.first.title, "N");

    /* another code's part starts again */
    qr_join_init(&j, buf);
    qr_parse_almanac(p1, (int)strlen(p1), &a);
    qr_join_add(&j, &a);
    const char *o = "ALMANAC:1;OPEN=memo;PART=1/2;ID=zz\nX";
    qr_parse_almanac(o, (int)strlen(o), &a);
    CHECK_EQ(qr_join_add(&j, &a), QR_JOIN_AGAIN);
    CHECK_EQ(qr_join_count(&j), 1);
    STREQ(j.first.id, "zz");

    /* too big together */
    static char part[QR_TEXT_MAX];
    qr_join_init(&j, buf);
    int rc = 0;
    for (int i = 1; i <= 5; i++) {
        int n = snprintf(part, sizeof(part), "ALMANAC:1;OPEN=memo;PART=%d/5;ID=big\n", i);
        memset(part + n, 'y', sizeof(part) - (size_t)n);
        qr_parse_almanac(part, (int)sizeof(part), &a);
        rc = qr_join_add(&j, &a);
        if (rc == QR_EBIG)
            break;
    }
    CHECK_EQ(rc, QR_EBIG);
    CHECK_EQ(qr_join_count(&j), 0);
}

int main(void)
{
    test_classify();
    test_wifi();
    test_mecard();
    test_almanac();
    test_join();
    TEST_MAIN_END();
}
