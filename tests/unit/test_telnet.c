/* test_telnet.c — the Telnet protocol (os/telnet.c). */

#include <string.h>

#include "os/telnet.h"
#include "test.h"

static uint8_t sent[256];
static int sent_n;

static void on_send(void *ctx, const void *d, int n)
{
    (void)ctx;
    memcpy(sent + sent_n, d, (size_t)n);
    sent_n += n;
}

#define IAC  255
#define WILL 251
#define WONT 252
#define DO   253
#define DONT 254
#define SB   250
#define SE   240

static bool sent_is(const uint8_t *want, int n)
{
    bool ok = sent_n == n && !memcmp(sent, want, (size_t)n);
    if (!ok) {
        fprintf(stderr, "sent:");
        for (int i = 0; i < sent_n; i++)
            fprintf(stderr, " %d", sent[i]);
        fprintf(stderr, "\n");
    }
    sent_n = 0;
    return ok;
}

int main(void)
{
    telnet_t t;
    uint8_t out[64];
    telnet_init(&t, "VT100", 60, 25, on_send, NULL);
    const uint8_t open[] = {IAC, DO, 3, IAC, WILL, 24, IAC, WILL, 31};
    CHECK(sent_is(open, sizeof(open)));

    /* a typical server's opening: ECHO and SGA offered, our TTYPE and NAWS acknowledged */
    const uint8_t srv[] = {IAC, WILL, 1, IAC, WILL, 3, IAC, DO, 24, IAC, DO, 31, 'h', 'i'};
    int n = telnet_rx(&t, srv, sizeof(srv), out);
    CHECK_EQ(n, 2);
    CHECK(!memcmp(out, "hi", 2));
    CHECK(t.remote_echo);
    const uint8_t rep[] = {IAC, DO, 1, IAC, SB, 31, 0, 60, 0, 25, IAC, SE};
    CHECK(sent_is(rep, sizeof(rep)));

    /* terminal type asked for */
    const uint8_t ask[] = {IAC, SB, 24, 1, IAC, SE};
    telnet_rx(&t, ask, sizeof(ask), out);
    const uint8_t is[] = {IAC, SB, 24, 0, 'V', 'T', '1', '0', '0', IAC, SE};
    CHECK(sent_is(is, sizeof(is)));

    /* other options refused once; a refusal of a refused one gets nothing */
    const uint8_t other[] = {IAC, DO, 39, IAC, WILL, 0, IAC, DONT, 39};
    telnet_rx(&t, other, sizeof(other), out);
    const uint8_t no[] = {IAC, WONT, 39, IAC, DONT, 0};
    CHECK(sent_is(no, sizeof(no)));

    /* the server stops echoing */
    const uint8_t wont[] = {IAC, WONT, 1};
    telnet_rx(&t, wont, 3, out);
    CHECK(!t.remote_echo);
    const uint8_t dont[] = {IAC, DONT, 1};
    CHECK(sent_is(dont, 3));

    /* data: IAC IAC is 0xFF, CR NUL a bare CR, commands split across reads */
    const uint8_t d1[] = {'a', IAC, IAC, '\r', 0, 'b', IAC};
    n = telnet_rx(&t, d1, sizeof(d1), out);
    CHECK_EQ(n, 4);
    CHECK(out[1] == 255 && out[2] == '\r' && out[3] == 'b');
    const uint8_t d2[] = {241, 'c', '\r', '\n'}; /* (IAC) NOP, then c CR LF */
    n = telnet_rx(&t, d2, sizeof(d2), out);
    CHECK_EQ(n, 3);
    CHECK(out[0] == 'c' && out[1] == '\r' && out[2] == '\n');
    CHECK_EQ(sent_n, 0);

    /* resize: NAWS again, with a 255 doubled */
    telnet_resize(&t, 255, 30);
    const uint8_t naws[] = {IAC, SB, 31, 0, 255, 255, 0, 30, IAC, SE};
    CHECK(sent_is(naws, sizeof(naws)));
    telnet_resize(&t, 255, 30);
    CHECK_EQ(sent_n, 0);

    /* to the server */
    uint8_t tx[16];
    CHECK_EQ(telnet_tx((const uint8_t *)"\r", 1, tx), 2);
    CHECK(tx[0] == '\r' && tx[1] == '\n');
    const uint8_t in[] = {'x', 255, '\r', 'y'};
    n = telnet_tx(in, 4, tx);
    CHECK_EQ(n, 6);
    CHECK(tx[1] == 255 && tx[2] == 255 && tx[3] == '\r' && tx[4] == 0 && tx[5] == 'y');
    TEST_MAIN_END();
}
