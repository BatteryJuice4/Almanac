/* test_link.c — PDA Link messages (os/link.c, docs/link.md). */

#include <string.h>

#include "os/crc32.h"
#include "os/link.h"
#include "test.h"

static bool parse(const char *s, link_req_t *r)
{
    return link_parse((const uint8_t *)s, (int)strlen(s), r);
}

static void test_parse(void)
{
    link_req_t r;
    CHECK(parse("PDA-LINK 1\nop: get\nkind: contact\nid: 4\nrev: 9c1a33f0\nfuture: x\n\n", &r));
    CHECK_EQ(r.version, 1);
    CHECK(!strcmp(r.op, "get"));
    CHECK(!strcmp(r.kind, "contact"));
    CHECK(!strcmp(r.id, "4"));
    CHECK(r.has_id);
    CHECK(!strcmp(r.rev, "9c1a33f0"));
    CHECK_EQ(r.len, 0);
    CHECK_EQ((int)r.utc, -1);

    /* CRLF lines, a body, numbers */
    CHECK(parse("PDA-LINK 1\r\nop: put\r\nfrom: 20\r\nutc: 1795000000\r\nlength: 5\r\n\r\nab\ncd",
                &r));
    CHECK(!strcmp(r.op, "put"));
    CHECK_EQ(r.from, 20);
    CHECK(r.utc == 1795000000LL);
    CHECK_EQ(r.len, 5);
    CHECK(!memcmp(r.body, "ab\ncd", 5));
    CHECK(!r.has_id);

    /* long values are cut to fit */
    char big[200];
    snprintf(big, sizeof(big), "PDA-LINK 1\nop: %s\n\n",
             "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz");
    CHECK(parse(big, &r));
    CHECK_EQ((int)strlen(r.op), (int)sizeof(r.op) - 1);

    /* not messages */
    CHECK(!parse("", &r));
    CHECK(!parse("HTTP/1.1 200\n\n", &r));
    CHECK(!parse("PDA-LINK 0\nop: x\n\n", &r));
    CHECK(!parse("PDA-LINK 1\nop: hello\n", &r));           /* no blank line */
    CHECK(!parse("PDA-LINK 1\nlength: 9\n\nshort", &r));    /* body too short */
    CHECK(!parse("PDA-LINK 1\nlength: 2\n\ntoo long", &r)); /* body too long */
    CHECK(!parse("PDA-LINK 1\nop: put\n\nbody, no length", &r));
    CHECK(parse("PDA-LINK 2\nop: hello\n\n", &r)); /* parsed; link_handle refuses it */
    CHECK_EQ(r.version, 2);
}

static void test_build(void)
{
    uint8_t buf[256];
    link_out_t o;
    link_reply_begin(&o, buf, sizeof(buf), true);
    link_reply_header(&o, "name", "My\nAlmanac"); /* a newline would end the header */
    link_reply_int(&o, "count", -3);
    int n = link_reply_end(&o, "hi", 2);
    const char want[] = "PDA-LINK 1\nstatus: ok\nname: My Almanac\ncount: -3\nlength: 2\n\nhi";
    CHECK_EQ(n, (int)strlen(want));
    CHECK(!memcmp(buf, want, (size_t)n));

    /* The body already in the buffer (as the sync screen does): moved after the headers. */
    memcpy(buf + 100, "BODY", 4);
    link_reply_begin(&o, buf, sizeof(buf), true);
    n = link_reply_end(&o, (const char *)buf + 100, 4);
    CHECK(n > 0 && !memcmp(buf + n - 4, "BODY", 4));

    /* A response parses as a message too. */
    link_req_t r;
    CHECK(link_parse(buf, n, &r));
    CHECK_EQ(r.len, 4);

    /* Errors */
    n = link_reply_error(buf, sizeof(buf), "no-sync", NULL);
    const char err[] = "PDA-LINK 1\nstatus: error\nerror: no-sync\napi: 1\n\n";
    CHECK_EQ(n, (int)strlen(err));
    CHECK(!memcmp(buf, err, (size_t)n));

    /* Too small */
    link_reply_begin(&o, buf, 20, true);
    link_reply_header(&o, "message", "this does not fit in twenty bytes");
    CHECK_EQ(link_reply_end(&o, NULL, 0), -1);
    link_reply_begin(&o, buf, 40, true);
    CHECK_EQ(link_reply_end(&o, "0123456789012345678901234567890", 31), -1);
}

static void test_crc(void)
{
    /* The standard check value of CRC-32 (IEEE), as zlib and docs/link.md use. */
    uint32_t c = crc32_update(crc32_update(0, NULL, 0), "123456789", 9);
    CHECK(c == 0xCBF43926u);
    /* chained in pieces */
    c = crc32_update(crc32_update(0, "1234", 4), "56789", 5);
    CHECK(c == 0xCBF43926u);
}

int main(void)
{
    test_parse();
    test_build();
    test_crc();
    TEST_MAIN_END();
}
