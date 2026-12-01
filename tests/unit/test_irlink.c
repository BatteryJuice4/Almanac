/*
 * test_irlink.c — the infrared beam link (os/irlink.c): framing, and two ends talking
 * through a simulated light path that can lose or damage frames.
 */
#include <string.h>

#include "os/crc32.h"
#include "os/irlink.h"
#include "test.h"

#define QMAX 65536

typedef struct {
    uint8_t q[QMAX];
    int n;
} pipe_t;

static pipe_t g_ab, g_ba; /* a -> b, b -> a */
static int g_drop_every, g_corrupt_every, g_frames;

static void tx(void *ctx, const uint8_t *w, int len)
{
    pipe_t *p = ctx;
    g_frames++;
    if (g_drop_every && g_frames % g_drop_every == 0) {
        return; /* lost in the air */
    }
    if (p->n + len > QMAX) {
        return;
    }
    memcpy(p->q + p->n, w, (size_t)len);
    if (g_corrupt_every && g_frames % g_corrupt_every == 0 && len > 6) {
        p->q[p->n + len / 2] ^= 0x10; /* a bit flipped */
    }
    p->n += len;
}

static irlink_ev_t deliver(irlink_t *to, pipe_t *p, uint32_t now)
{
    irlink_ev_t e = irlink_feed(to, p->q, p->n, now);
    p->n = 0;
    return e;
}

static uint8_t g_abuf[8192], g_bbuf[8192];

/* Runs sender a and receiver b until something final happens, or 60 s of fake time. */
static void run(irlink_t *a, irlink_t *b, irlink_ev_t *ea, irlink_ev_t *eb, uint32_t *t)
{
    *ea = *eb = IRL_NONE;
    for (uint32_t now = *t; now < *t + 60000; now += 5) {
        irlink_ev_t e = irlink_tick(a, now);
        if (e != IRL_NONE && e != IRL_PEER) {
            *ea = e;
        }
        e = irlink_tick(b, now);
        if (e != IRL_NONE) {
            *eb = e;
        }
        e = deliver(b, &g_ab, now);
        if (e != IRL_NONE) {
            *eb = e;
        }
        e = deliver(a, &g_ba, now);
        if (e != IRL_NONE && e != IRL_PEER) {
            *ea = e;
        }
        if (*ea != IRL_NONE && (a->mode != IRLINK_SEND)) {
            *t = now;
            return;
        }
    }
    *t += 60000;
}

static void setup(irlink_t *a, irlink_t *b, int bcap)
{
    g_ab.n = g_ba.n = 0;
    g_frames = 0;
    irlink_init(a, tx, &g_ab, g_abuf, sizeof(g_abuf), "Sender");
    irlink_init(b, tx, &g_ba, g_bbuf, bcap, "Receiver");
    irlink_listen(b, true);
}

static void test_framing(void)
{
    /* CRC-16/X.25 check value ("123456789" -> 0x906E). */
    CHECK_EQ(irlink_fcs((const uint8_t *)"123456789", 9), 0x906E);
    uint8_t p[] = {0x01, 0xC0, 0xC1, 0x7D, 0x42};
    uint8_t w[64];
    int n = irlink_wrap(p, sizeof(p), w, sizeof(w));
    CHECK(n > 0);
    CHECK_EQ(w[0], 0xC0);
    CHECK_EQ(w[n - 1], 0xC1);
    for (int i = 2; i < n - 1; i++) {
        CHECK(w[i] != 0xC0 && w[i] != 0xC1); /* escaped inside */
    }
    CHECK_EQ(irlink_wrap(p, sizeof(p), w, 4), -1);
}

static void fill(int len, uint32_t seed)
{
    for (int i = 0; i < len; i++) {
        seed = seed * 1103515245u + 12345u;
        g_abuf[i] = (uint8_t)(seed >> 16); /* includes 0xC0/0xC1/0x7D */
    }
}

static void test_transfer(int len, int drop, int corrupt)
{
    irlink_t a, b;
    setup(&a, &b, sizeof(g_bbuf));
    g_drop_every = drop;
    g_corrupt_every = corrupt;
    fill(len, (uint32_t)len);
    uint32_t t = 0;
    irlink_ev_t ea, eb;
    irlink_send(&a, len, t);
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_SENT);
    CHECK_EQ(irlink_received(&b), len);
    CHECK(memcmp(g_abuf, g_bbuf, (size_t)len) == 0);
    CHECK(!strcmp(irlink_peer(&a), "Receiver"));
    CHECK(!strcmp(irlink_from(&b), "Sender"));
    g_drop_every = g_corrupt_every = 0;
}

static void test_busy_and_big(void)
{
    irlink_t a, b;
    uint32_t t = 0;
    irlink_ev_t ea, eb;
    /* Too big for the receiver's buffer. */
    setup(&a, &b, 1000);
    fill(2000, 7);
    irlink_send(&a, 2000, t);
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_TOO_BIG);
    CHECK_EQ(irlink_received(&b), 0);
    /* A beam held (not yet answered): the next sender is told busy. */
    setup(&a, &b, sizeof(g_bbuf));
    fill(100, 9);
    irlink_send(&a, 100, t);
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_SENT);
    irlink_send(&a, 100, t);
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_BUSY);
    CHECK(!strcmp(irlink_peer(&a), "Receiver")); /* says who is busy */
    irlink_release(&b);
    irlink_send(&a, 100, t);
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_SENT);
}

/* refuse (another beam is being offered): new senders are told busy, and one already
 * under way gets "busy" in place of its last ack, so nothing is acked and then dropped. */
static void test_refuse(void)
{
    irlink_t a, b;
    uint32_t t = 0;
    irlink_ev_t ea, eb;
    setup(&a, &b, sizeof(g_bbuf));
    b.refuse = true;
    fill(100, 11);
    irlink_send(&a, 100, t);
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_BUSY);
    CHECK_EQ(irlink_received(&b), 0);

    setup(&a, &b, sizeof(g_bbuf));
    fill(3 * IRLINK_CHUNK, 12);
    irlink_send(&a, 3 * IRLINK_CHUNK, t);
    for (uint32_t now = t; !b.receiving && now < t + 5000; now += 5) { /* until it starts */
        irlink_tick(&a, now);
        irlink_tick(&b, now);
        deliver(&b, &g_ab, now);
        deliver(&a, &g_ba, now);
    }
    CHECK(b.receiving);
    b.refuse = true;
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_BUSY);
    CHECK(eb != IRL_RECEIVED);
    CHECK_EQ(irlink_received(&b), 0);
    b.refuse = false; /* the offer was answered: the next try goes through */
    irlink_send(&a, 3 * IRLINK_CHUNK, t);
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_SENT);
    CHECK_EQ(irlink_received(&b), 3 * IRLINK_CHUNK);
}

static void test_nobody_and_gone(void)
{
    irlink_t a, b;
    uint32_t t = 0;
    /* Nobody there: it keeps probing (no event), every IRLINK_PROBE_MS. */
    setup(&a, &b, sizeof(g_bbuf));
    irlink_listen(&b, false);
    fill(10, 3);
    irlink_send(&a, 10, t);
    int probes = 0;
    for (uint32_t now = 0; now < 1000; now += 5) {
        int before = g_frames;
        CHECK_EQ(irlink_tick(&a, now), IRL_NONE);
        probes += g_frames - before;
        deliver(&b, &g_ab, now);
    }
    CHECK(probes >= 3 && probes <= 5);
    CHECK_EQ(a.mode, IRLINK_SEND);
    /* The receiver goes away part way: the sender gives up, the receiver drops it. */
    setup(&a, &b, sizeof(g_bbuf));
    fill(3000, 5);
    irlink_send(&a, 3000, 0);
    irlink_ev_t ea = IRL_NONE;
    uint32_t now;
    for (now = 0; now < 20000 && ea != IRL_FAILED; now += 5) {
        irlink_ev_t e = irlink_tick(&a, now);
        if (e != IRL_NONE && e != IRL_PEER) {
            ea = e;
        }
        irlink_tick(&b, now);
        if (g_frames < 8) { /* in view for the first few frames only */
            deliver(&b, &g_ab, now);
            deliver(&a, &g_ba, now);
        } else {
            g_ab.n = g_ba.n = 0;
        }
    }
    CHECK_EQ(ea, IRL_FAILED);
    CHECK_EQ(irlink_received(&b), 0);
    CHECK(b.receiving); /* still waiting... */
    irlink_tick(&b, now + IRLINK_IDLE_MS);
    CHECK(!b.receiving); /* ...until IRLINK_IDLE_MS without a frame */
}

static void test_damaged_beam(void)
{
    /* A beam whose CRC-32 does not match (sender's buffer changed after start): NAK. */
    irlink_t a, b;
    setup(&a, &b, sizeof(g_bbuf));
    fill(500, 11);
    irlink_send(&a, 500, 0);
    a.crc ^= 1;
    uint32_t t = 0;
    irlink_ev_t ea, eb;
    run(&a, &b, &ea, &eb, &t);
    CHECK_EQ(ea, IRL_FAILED);
    CHECK_EQ(irlink_received(&b), 0);
}

int main(void)
{
    test_framing();
    test_transfer(0, 0, 0);
    test_transfer(1, 0, 0);
    test_transfer(IRLINK_CHUNK, 0, 0);
    test_transfer(IRLINK_CHUNK + 1, 0, 0);
    test_transfer(8192, 0, 0);
    test_transfer(8192, 3, 0); /* every 3rd frame lost */
    test_transfer(8192, 0, 4); /* every 4th frame damaged */
    test_transfer(5000, 5, 7);
    test_busy_and_big();
    test_refuse();
    test_nobody_and_gone();
    test_damaged_beam();
    TEST_MAIN_END();
}
