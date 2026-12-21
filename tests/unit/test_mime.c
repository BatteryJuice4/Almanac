/* test_mime.c — os/mime.c: header fields, encoded words, addresses, dates, MIME bodies
 * (multipart, quoted-printable, base64, charsets, HTML, format=flowed, partial messages)
 * and writing messages that read back the same. */
#include <string.h>

#include "os/mime.h"
#include "test.h"

#define STREQ(a, b) CHECK(!strcmp((a), (b)))

static int body_of(const char *msg, char *out, int cap, mime_body_t *b)
{
    return mime_body(msg, (int)strlen(msg), out, cap, b);
}

static void test_headers(void)
{
    const char *m = "From: Ann <ann@example.org>\r\n"
                    "Subject: A long\r\n"
                    "\tsubject line\r\n"
                    "X-Empty:\r\n"
                    "\r\n"
                    "Subject: not a header\r\n";
    int n = (int)strlen(m);
    char v[64];
    CHECK_EQ(mime_header(m, n, "subject", v, sizeof(v)), 19);
    STREQ(v, "A long subject line");
    CHECK_EQ(mime_header(m, n, "X-Empty", v, sizeof(v)), 0);
    CHECK_EQ(mime_header(m, n, "To", v, sizeof(v)), -1);
    CHECK_EQ(mime_header(m, n, "From", v, 8), 7); /* cut to fit */
    STREQ(v, "Ann <an");
    CHECK_EQ(mime_body_start(m, n), (int)(strstr(m, "\r\n\r\n") - m) + 4);
    CHECK_EQ(mime_body_start("\nbody", 5), 1);
    CHECK_EQ(mime_body_start("A: b\n", 5), 5);
}

static void test_words(void)
{
    char o[128];
    mime_decode_words("=?UTF-8?Q?Caf=C3=A9_au_lait?=", o, sizeof(o));
    STREQ(o, "Caf\xc3\xa9 au lait");
    mime_decode_words("=?iso-8859-1?q?Andr=E9?= Smith", o, sizeof(o));
    STREQ(o, "Andr\xc3\xa9 Smith");
    mime_decode_words("=?UTF-8?B?SGVsbG8=?= =?UTF-8?B?IHdvcmxk?=", o, sizeof(o));
    STREQ(o, "Hello world"); /* space between encoded words dropped */
    mime_decode_words("Re: =?utf-8?b?w7xiZXI=?= dinner", o, sizeof(o));
    STREQ(o, "Re: \xc3\xbc"
             "ber dinner");
    mime_decode_words("plain =?bad", o, sizeof(o));
    STREQ(o, "plain =?bad");
    mime_decode_words("caf\xe9", o, sizeof(o)); /* raw Latin-1 byte */
    STREQ(o, "caf\xc3\xa9");
    mime_decode_words("=?x-unknown?Q?a=E9b?=", o, sizeof(o));
    STREQ(o, "a?b");
    mime_decode_words("=?UTF-8?Q?=C3=A9=C3=A9=C3=A9?=", o, 6); /* whole characters only */
    STREQ(o, "\xc3\xa9\xc3\xa9");
}

static void test_addresses(void)
{
    const char *list = "Ann Smith <ann@x.org>, bob@y.org, \"Smith, Carol\" <carol@z.org>,"
                       " dave@w.org (Dave W), team: eve@v.org, fay@u.org;, "
                       "=?UTF-8?Q?Ren=C3=A9?= <rene@t.org>";
    const char *p = list;
    char name[64], email[64];
    CHECK(mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));
    STREQ(name, "Ann Smith");
    STREQ(email, "ann@x.org");
    CHECK(mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));
    STREQ(name, "");
    STREQ(email, "bob@y.org");
    CHECK(mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));
    STREQ(name, "Smith, Carol");
    STREQ(email, "carol@z.org");
    CHECK(mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));
    STREQ(name, "Dave W");
    STREQ(email, "dave@w.org");
    CHECK(mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));
    STREQ(email, "eve@v.org");
    CHECK(mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));
    STREQ(email, "fay@u.org");
    CHECK(mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));
    STREQ(name, "Ren\xc3\xa9");
    STREQ(email, "rene@t.org");
    CHECK(!mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));

    p = "undisclosed-recipients:;";
    CHECK(!mime_addr_next(&p, name, sizeof(name), email, sizeof(email)));

    char d[64];
    mime_addr_display("\"Ann\" <ann@x.org>", d, sizeof(d));
    STREQ(d, "Ann");
    mime_addr_display("<b@y.org>", d, sizeof(d));
    STREQ(d, "b@y.org");
    /* empty addresses are passed over (fuzzing found these looping for ever) */
    mime_addr_display("<>, \"\" <>, (), c@z.org", d, sizeof(d));
    STREQ(d, "c@z.org");
    mime_addr_display("<> ()", d, sizeof(d));
    STREQ(d, "");
}

static void test_dates(void)
{
    int64_t t;
    CHECK(mime_parse_date("Fri, 4 Dec 2026 10:42:00 -0500", &t));
    CHECK_EQ(t, 1796398920LL); /* 2026-12-04 15:42:00 UTC */
    int64_t t2;
    CHECK(mime_parse_date("4 Dec 2026 15:42 GMT", &t2));
    CHECK_EQ(t2, t);
    CHECK(mime_parse_date("Fri, 04 Dec 26 07:42:00 PST", &t2));
    CHECK_EQ(t2, t);
    CHECK(mime_parse_date(" Fri, 4 Dec 2026 16:42:00 +0100 (CET)", &t2));
    CHECK_EQ(t2, t);
    CHECK(!mime_parse_date("yesterday", &t2));
    char s[48];
    mime_format_date(t, 60, s, sizeof(s));
    CHECK(!strcmp(s + 3, ", 04 Dec 2026 16:42:00 +0100"));
    CHECK(!strncmp(s, "Fri", 3));
    mime_format_date(t, -330, s, sizeof(s));
    CHECK(!strcmp(s + 5, "04 Dec 2026 10:12:00 -0530"));
}

static void test_summary(void)
{
    const char *m = "Date: Fri, 4 Dec 2026 10:42:00 -0500\r\n"
                    "From: =?UTF-8?Q?Jos=C3=A9?= <jose@example.org>\r\n"
                    "Subject: =?UTF-8?B?w4lsw6g=?= notes\r\n"
                    "Message-ID: <abc@example.org>\r\n\r\nHi\r\n";
    mime_summary_t s;
    CHECK_EQ(mime_summary(m, (int)strlen(m), &s), 0);
    STREQ(s.from, "Jos\xc3\xa9");
    STREQ(s.from_addr, "jose@example.org");
    STREQ(s.subject, "\xc3\x89l\xc3\xa8 notes");
    STREQ(s.message_id, "<abc@example.org>");
    CHECK_EQ(s.date, 1796398920LL);
    CHECK_EQ(mime_summary("\r\nbody", 6, &s), -1);
}

static void test_plain_bodies(void)
{
    char out[512];
    mime_body_t b;
    body_of("Subject: x\r\n\r\nLine one\r\nLine two\r\n\r\n", out, sizeof(out), &b);
    STREQ(out, "Line one\nLine two");
    CHECK(!b.html && !b.truncated && b.n_attach == 0);

    body_of("Content-Type: text/plain; charset=utf-8\r\n"
            "Content-Transfer-Encoding: quoted-printable\r\n\r\n"
            "Caf=C3=A9 =3D good, a very long line that is=\r\n soft broken\r\n",
            out, sizeof(out), &b);
    STREQ(out, "Caf\xc3\xa9 = good, a very long line that is soft broken");

    body_of("Content-Type: text/plain; charset=\"iso-8859-1\"\r\n"
            "Content-Transfer-Encoding: base64\r\n\r\n"
            "Q2Fm6SBkZSBsYQ0K\r\ncGFpeA==\r\n",
            out, sizeof(out), &b);
    STREQ(out, "Caf\xc3\xa9 de la\npaix");

    body_of("Content-Type: text/plain; charset=windows-1252\r\n\r\n\x93quoted\x94 \x96 dash\r\n",
            out, sizeof(out), &b);
    STREQ(out, "\xe2\x80\x9cquoted\xe2\x80\x9d \xe2\x80\x93 dash");

    /* bad UTF-8 in a UTF-8 part: the stray byte as Windows-1252 */
    body_of("Content-Type: text/plain; charset=utf-8\r\n\r\nna\xefve\r\n", out, sizeof(out), &b);
    STREQ(out, "na\xc3\xafve");

    /* too small a buffer */
    body_of("Subject: x\r\n\r\n0123456789abcdef\r\n", out, 8, &b);
    STREQ(out, "0123456");
    CHECK(b.truncated);
}

static void test_flowed(void)
{
    char out[512];
    mime_body_t b;
    body_of("Content-Type: text/plain; format=flowed\r\n\r\n"
            "This is a soft \r\nbroken paragraph.\r\n"
            "Hard break.\r\n"
            " From space-stuffed\r\n"
            "> quoted soft \r\n> continued\r\n"
            "-- \r\nSig\r\n",
            out, sizeof(out), &b);
    STREQ(out, "This is a soft broken paragraph.\nHard break.\nFrom space-stuffed\n"
               "> quoted soft continued\n-- \nSig");
    body_of("Content-Type: text/plain; format=flowed; delsp=yes\r\n\r\nab \r\ncd\r\n", out,
            sizeof(out), &b);
    STREQ(out, "abcd");
}

static void test_multipart(void)
{
    const char *m = "MIME-Version: 1.0\r\n"
                    "Content-Type: multipart/mixed; boundary=\"OUTER\"\r\n\r\n"
                    "This is a multi-part message.\r\n"
                    "--OUTER\r\n"
                    "Content-Type: multipart/alternative; boundary=INNER\r\n\r\n"
                    "--INNER\r\n"
                    "Content-Type: text/plain; charset=utf-8\r\n\r\n"
                    "Plain version\r\n"
                    "--INNER\r\n"
                    "Content-Type: text/html\r\n\r\n"
                    "<p>HTML version</p>\r\n"
                    "--INNER--\r\n"
                    "--OUTER\r\n"
                    "Content-Type: image/jpeg; name=\"photo.jpg\"\r\n"
                    "Content-Transfer-Encoding: base64\r\n"
                    "Content-Disposition: attachment; filename=\"photo.jpg\"\r\n\r\n"
                    "AAAAAAAA\r\nAAAA\r\n"
                    "--OUTER\r\n"
                    "Content-Type: application/pdf\r\n"
                    "Content-Disposition: attachment; filename*=UTF-8''r%C3%A9sum%C3%A9.pdf\r\n\r\n"
                    "%PDF\r\n"
                    "--OUTER--\r\n"
                    "epilogue\r\n";
    char out[256];
    mime_body_t b;
    body_of(m, out, sizeof(out), &b);
    STREQ(out, "Plain version");
    CHECK(!b.html && !b.cut);
    CHECK_EQ(b.n_attach, 2);
    STREQ(b.attach[0].name, "photo.jpg");
    STREQ(b.attach[0].type, "image/jpeg");
    CHECK_EQ(b.attach[0].size, 9);
    STREQ(b.attach[1].name, "r\xc3\xa9sum\xc3\xa9.pdf");

    /* HTML only, cut short in the middle (a partial download) */
    const char *h = "Content-Type: multipart/alternative; boundary=b1\r\n\r\n"
                    "--b1\r\n"
                    "Content-Type: text/html; charset=utf-8\r\n"
                    "Content-Transfer-Encoding: quoted-printable\r\n\r\n"
                    "<html><head><style>p { color: red }</style><title>T</title></head>"
                    "<body><p>Hello&nbsp;<b>there</b>,</p>\r\n<p>Line&amp;two<br>three &#233;"
                    " &rsquo;x&rsquo; &bogus; a&lt;b</p><ul><li>one</li><li>two</li></ul>"
                    "<!-- a <comment> --><div>Last=\r\n line</di";
    body_of(h, out, sizeof(out), &b);
    STREQ(out, "Hello there,\n\nLine&two\nthree \xc3\xa9 \xe2\x80\x99x\xe2\x80\x99 &bogus; a<b"
               "\n\n- one\n- two\n\nLast line");
    CHECK(b.html && b.cut);

    /* HTML newsletters: a hidden preheader, a tracking pixel, links numbered and listed, an
     * address shown as itself, alt text, numbered lists, emphasis only with marks */
    const char *nl = "Content-Type: text/html; charset=utf-8\r\n\r\n"
                     "<div style=\"display: none; max-height:0\">Preheader <b>junk</b></div>"
                     "<h2>News</h2><p>Read <a href=\"https://x.test/a?utm_source=m&amp;b=1&amp;utm_x=2&amp;c=2#top\">our <em>new</em> post</a>"
                     " or <a href='https://x.test/'>x.test</a>.<img src=t.gif width=1 height=1>"
                     "<img alt=\"Caf\xc3\xa9 photo\" src=p.jpg></p><ol><li>one</li><li>two</li></ol>"
                     "<p>2*3 and snake_case <strong>bold <i>both</i></strong></p>"
                     "<span hidden>gone</span><a href=\"mailto:me@x.test\">mail</a>\r\n";
    char big[512];
    mime_body(nl, (int)strlen(nl), big, sizeof(big), &b);
    STREQ(big, "News\n\nRead our new post [1] or x.test.[Caf\xc3\xa9 photo]\n\n1. one\n2. two\n\n"
               "2*3 and snake_case bold both\n\nmail\n\n---\n[1] https://x.test/a?b=1&c=2#top");
    mime_body_marks(nl, (int)strlen(nl), big, sizeof(big), &b);
    STREQ(big, "**News**\n\nRead our _new_ post [1] or x.test.[Caf\xc3\xa9 photo]\n\n1. one\n2. two\n\n"
               "2\\*3 and snake\\_case **bold _both_**\n\nmail\n\n---\n[1] https://x.test/a?b=1&c=2#top");

    /* RFC 2231 continuations */
    const char *c = "Content-Type: multipart/mixed; boundary=z\r\n\r\n--z\r\n\r\ntext\r\n--z\r\n"
                    "Content-Type: application/octet-stream;\r\n name*0=\"long\";\r\n"
                    " name*1=\"name.bin\"\r\n\r\nxx\r\n--z--\r\n";
    body_of(c, out, sizeof(out), &b);
    STREQ(out, "text");
    CHECK_EQ(b.n_attach, 1);
    STREQ(b.attach[0].name, "longname.bin");
}

static void test_write(void)
{
    static char buf[4096];
    fs_writer_t w;
    fs_writer_open_mem(&w, buf, sizeof(buf));
    char longp[300];
    strcpy(longp, "");
    for (int i = 0; i < 12; i++)
        strcat(longp, i ? " word word" : "word word");
    char text[600];
    snprintf(text, sizeof(text), "Hello Bob,\n\n%s\n> quoted line\nFrom here\n-- \nAnn", longp);
    mime_out_t o = {
        .from = "Ann Smith <ann@example.org>",
        .to = "Bob <bob@x.org>, \"Lee, Carol\" <carol@y.org>",
        .cc = "",
        .bcc = "hidden@z.org",
        .subject = "Lunch on Friday",
        .in_reply_to = "<orig@x.org>",
        .references = "<a@x.org> <orig@x.org>",
        .text = text,
        .date = 1796398920LL,
        .offset_min = -300,
        .rand = {0x12345678, 0x9abcdef0},
    };
    char id[128];
    mime_write(&w, &o, id, sizeof(id));
    int n = fs_writer_mem_end(&w);
    CHECK(n > 0 && n < (int)sizeof(buf) - 1);
    buf[n > 0 ? n : 0] = 0;
    STREQ(id, "<123456789abcdef0.1796398920@example.org>");
    char v[200];
    mime_header(buf, n, "Date", v, sizeof(v));
    CHECK(!strcmp(v + 3, ", 04 Dec 2026 10:42:00 -0500"));
    mime_header(buf, n, "To", v, sizeof(v));
    STREQ(v, "Bob <bob@x.org>, \"Lee, Carol\" <carol@y.org>");
    CHECK_EQ(mime_header(buf, n, "Cc", v, sizeof(v)), -1);
    mime_header(buf, n, "Bcc", v, sizeof(v));
    STREQ(v, "hidden@z.org");
    mime_header(buf, n, "In-Reply-To", v, sizeof(v));
    STREQ(v, "<orig@x.org>");
    mime_header(buf, n, "Content-Type", v, sizeof(v));
    STREQ(v, "text/plain; charset=utf-8; format=flowed");
    /* every line short and CRLF-ended */
    int col = 0;
    for (int i = 0; i < n; i++) {
        if (buf[i] == '\n') {
            CHECK(i > 0 && buf[i - 1] == '\r');
            col = 0;
        } else if (++col > 78) {
            CHECK(!"line too long");
            break;
        }
    }
    /* reads back to the same text */
    char out[1024];
    mime_body_t b;
    mime_body(buf, n, out, sizeof(out), &b);
    STREQ(out, text);

    /* non-ASCII: encoded subject and quoted-printable body */
    fs_writer_open_mem(&w, buf, sizeof(buf));
    mime_out_t u = {.from = "Jos\xc3\xa9 <j@x.org>",
                    .to = "a@b.org",
                    .subject = "R\xc3\xa9sum\xc3\xa9 attached",
                    .text = "> Caf\xc3\xa9 = nice\nYes",
                    .date = 0,
                    .rand = {1, 2}};
    mime_write(&w, &u, NULL, 0);
    n = fs_writer_mem_end(&w);
    CHECK(n > 0 && n < (int)sizeof(buf) - 1);
    buf[n > 0 ? n : 0] = 0;
    CHECK(strstr(buf, "Subject: =?UTF-8?B?") != NULL);
    CHECK(strstr(buf, "quoted-printable") != NULL);
    mime_summary_t s;
    mime_summary(buf, n, &s);
    STREQ(s.subject, "R\xc3\xa9sum\xc3\xa9 attached");
    STREQ(s.from, "Jos\xc3\xa9");
    mime_body(buf, n, out, sizeof(out), &b);
    STREQ(out, "> Caf\xc3\xa9 = nice\nYes");
}

static void test_reply_subject(void)
{
    char s[64];
    mime_reply_subject("Lunch", "Re: ", s, sizeof(s));
    STREQ(s, "Re: Lunch");
    mime_reply_subject("RE: Lunch", "Re: ", s, sizeof(s));
    STREQ(s, "RE: Lunch");
    mime_reply_subject("Re: Lunch", "Fwd: ", s, sizeof(s));
    STREQ(s, "Fwd: Re: Lunch");
    mime_reply_subject("FW: Lunch", "Fwd: ", s, sizeof(s));
    STREQ(s, "FW: Lunch");
}

int main(void)
{
    test_headers();
    test_words();
    test_addresses();
    test_dates();
    test_summary();
    test_plain_bodies();
    test_flowed();
    test_multipart();
    test_write();
    test_reply_subject();
    TEST_MAIN_END();
}
