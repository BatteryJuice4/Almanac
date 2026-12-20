/* test_sms.c — SMS PDUs (os/sms_pdu.c) against examples from 3GPP TS 23.040 / 23.038
 * and common modem traces: 7-bit packing, the extension table, UCS-2 with a surrogate
 * pair, splitting with concatenation headers, alphanumeric senders, time zones, and
 * numbers written two ways. */
#include <stdio.h>
#include <string.h>

#include "os/dt.h"
#include "os/sms_pdu.h"
#include "test.h"
#include "test_data.h"

static void test_decode_known(void)
{
    /* The classic example: "hellohello" from 27838890001, 1999-03-29 15:16:59 +02:00 */
    sms_deliver_t d;
    CHECK(sms_decode_deliver(
        "07917283010010F5040BC87238880900F10000993092516195800AE8329BFD4697D9EC37", &d));
    CHECK(!strcmp(d.text, "hellohello"));
    CHECK(!strcmp(d.from, "27838890001"));
    int64_t t = (int64_t)dt_days_from_civil(1999, 3, 29) * 86400 + 13 * 3600 + 16 * 60 + 59;
    CHECK(d.time == t);
    CHECK_EQ(d.total, 1);
    CHECK(!sms_decode_deliver("0011", &d));       /* too short */
    CHECK(!sms_decode_deliver("07917283ZZ", &d)); /* not hex */
}

/* The network's news about voicemail: not a text (TS 23.038 4, TS 23.040 9.2.3.24.2) */
static void test_voicemail(void)
{
    sms_deliver_t d;
    CHECK(sms_decode_deliver("0004038155F500006221911490000000", &d)); /* an ordinary one first */
    CHECK_EQ(d.voicemail, -1);
    CHECK(!d.discard);
    char hex[SMS_PDU_HEX_MAX];
    int n = sms_encode_deliver("+15550000", 1765000000, " ", 1, 0, hex, sizeof(hex));
    CHECK(n > 0);
    memcpy(hex + n - 20, "C8", 2); /* on, voicemail, discard; no header: how many is not said */
    CHECK(sms_decode_deliver(hex, &d));
    CHECK(d.discard);
    CHECK(d.voicemail > 0);
    memcpy(hex + n - 20, "C0", 2); /* none left */
    CHECK(sms_decode_deliver(hex, &d));
    CHECK_EQ(d.voicemail, 0);
    memcpy(hex + n - 20, "C9", 2); /* a fax */
    CHECK(sms_decode_deliver(hex, &d));
    CHECK_EQ(d.voicemail, -1);
}

static void test_submit_known(void)
{
    /* "hellohello" to +46708251358, no validity period: the 7-bit packing is the
     * standard's E8329BFD4697D9EC37 */
    char hex[SMS_PDU_HEX_MAX];
    int len = 0;
    int n = sms_encode_submit("+46708251358", "hellohello", 1, 0, hex, sizeof(hex), &len);
    CHECK(n > 0);
    CHECK(!strcmp(hex, "0001000B916407281553F800000AE8329BFD4697D9EC37"));
    CHECK_EQ(len, n / 2 - 1);
}

static void roundtrip(const char *text, int want_parts, sms_alphabet_t want_alpha)
{
    sms_alphabet_t a;
    int left;
    int parts = sms_parts(text, &a, &left);
    CHECK_EQ(parts, want_parts);
    CHECK_EQ((int)a, (int)want_alpha);
    char joined[SMS_TEXT_MAX * 4 + 1] = "";
    for (int p = 1; p <= parts; p++) {
        char sub[SMS_PDU_HEX_MAX], del[SMS_PDU_HEX_MAX];
        int len;
        CHECK(sms_encode_submit("07700900123", text, p, 42, sub, sizeof(sub), &len) > 0);
        CHECK(len <= 164); /* what AT+CMGS takes */
        sms_deliver_t s;
        CHECK(sms_decode_submit(sub, &s));
        CHECK(!strcmp(s.from, "07700900123"));
        CHECK_EQ(s.total, parts);
        CHECK_EQ(s.seq, p);
        CHECK(!sms_decode_deliver(sub, &s)); /* not a DELIVER */
        CHECK(sms_encode_deliver("+447700900123", 1765000000, text, p, 42, del, sizeof(del)) > 0);
        sms_deliver_t d;
        CHECK(sms_decode_deliver(del, &d));
        CHECK(!strcmp(d.from, "+447700900123"));
        CHECK(d.time == 1765000000);
        CHECK_EQ(d.total, parts);
        CHECK_EQ(d.seq, p);
        CHECK_EQ(d.ref, parts > 1 ? 42 : 0);
        strcat(joined, d.text);
    }
    CHECK(!strcmp(joined, text));
}

static void test_roundtrips(void)
{
    roundtrip("Hi", 1, SMS_GSM7);
    roundtrip("Price: 5\xE2\x82\xAC {ok} [x] ~ | \\ ^ \xC3\xA9t\xC3\xA9 \xC3\x85", 1, SMS_GSM7);
    roundtrip("\xCE\xB1\xCE\xB2 \xE2\x9C\x93 \xF0\x9F\x98\x80", 1, SMS_UCS2); /* aβ ✓ 😀 */
    char t[1300];
    memset(t, 'a', 160);
    t[160] = 0;
    roundtrip(t, 1, SMS_GSM7);
    t[160] = 'b';
    t[161] = 0;
    roundtrip(t, 2, SMS_GSM7); /* 153 + 8 */
    /* a euro sign (two septets) is never split across parts */
    memset(t, 'a', 152);
    strcpy(t + 152, "\xE2\x82\xAC and a longer tail"); /* 152 + 2 + 18 septets */
    roundtrip(t, 2, SMS_GSM7);
    memset(t, 'a', 300);
    t[300] = 0;
    t[0] = (char)0xD0; /* "Ð" is not GSM: 299 a + Ð... make it valid UTF-8 */
    t[1] = (char)0x96;
    roundtrip(t, 5, SMS_UCS2); /* 299 units / 67 */
    memset(t, 'x', 153 * 8);
    t[153 * 8] = 0;
    roundtrip(t, 8, SMS_GSM7);
    t[153 * 8] = 'y';
    t[153 * 8 + 1] = 0;
    CHECK_EQ(sms_parts(t, NULL, NULL), 0);      /* too long */
    CHECK_EQ(sms_parts("\xFF", NULL, NULL), 0); /* not UTF-8 */
    int left;
    CHECK_EQ(sms_parts("abc", NULL, &left), 1);
    CHECK_EQ(left, 157);
}

static void test_names_and_zones(void)
{
    char hex[SMS_PDU_HEX_MAX];
    CHECK(sms_encode_deliver("Bank", 1765000000, "Code 1234", 1, 0, hex, sizeof(hex)) > 0);
    sms_deliver_t d;
    CHECK(sms_decode_deliver(hex, &d));
    CHECK(!strcmp(d.from, "Bank"));
    CHECK(!strcmp(d.text, "Code 1234"));
    /* stamped 1999-03-29 10:00:00 at -05:00 (20 quarters, minus bit): 15:00 UTC */
    CHECK(sms_decode_deliver("07917283010010F5040BC87238880900F1000099309201000"
                             "00A0AE8329BFD4697D9EC37",
                             &d));
    CHECK(d.time == (int64_t)dt_days_from_civil(1999, 3, 29) * 86400 + 15 * 3600);

    CHECK(sms_number_same("+44 7700 900123", "07700-900123"));
    CHECK(sms_number_same("+447700900123", "+447700900123"));
    CHECK(!sms_number_same("+447700900123", "+447700900124"));
    CHECK(!sms_number_same("12345", "112345")); /* short codes exactly */
    CHECK(sms_number_same("Bank", "Bank"));
    char c[SMS_NUM_MAX];
    sms_number_clean("+1 (555) 010-9999", c, sizeof(c));
    CHECK(!strcmp(c, "+15550109999"));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_decode_known();
    test_submit_known();
    test_voicemail();
    test_roundtrips();
    test_names_and_zones();
    TEST_MAIN_END();
}
