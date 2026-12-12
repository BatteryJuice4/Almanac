/*
 * mesh_fake.c — a simulated Meshtastic module behind the expansion UART: it speaks the
 * bridge protocol (docs/meshtastic.md) like the real bridge firmware will, with three
 * other nodes. Scripts drive it with `mesh ...` (sim/README.md).
 */
#include <stdio.h>
#include <string.h>

#include "os/mesh_proto.h"
#include "hal.h"
#include "sim.h"

#define QUEUE 32

static bool s_on, s_silent;
static mesh_rx_t s_rx;
static uint8_t s_seq;
static int s_ack_status = MESH_DELIVERED;
static uint32_t s_next_id = 0x5EED0001;
static mesh_text_t s_queue[QUEUE]; /* received texts not yet answered with GOT */
static int s_queue_n;
static char s_last_sent[MESH_TEXT_MAX + 1];
static uint32_t s_last_to;
static int s_sent_n;

static const mesh_info_t s_info = {.version = 1,
                                   .num = 0xA1B2C3D4,
                                   .short_name = "PDA1",
                                   .long_name = "Almanac Radio",
                                   .firmware = "2.6.11-bridge1",
                                   .channel = "LongFast",
                                   .region = 1};
static const mesh_node_t s_nodes[] = {
    {0x0A11CE01, "ANA", "Ana Ng", 0, 7, 0, 86},
    {0x0BA5E002, "BASE", "Base Camp", 0, -3, 1, 0xFF},
    {0x07B07003, "TBOT", "Trail Bot", 0, -11, 3, 54},
};
#define NODE_N (int)(sizeof(s_nodes) / sizeof(s_nodes[0]))

static void out(uint8_t type, uint8_t seq, const uint8_t *p, int len)
{
    uint8_t f[MESH_FRAME_MAX];
    int n = mesh_frame(type, seq, p, len, f);
    if (n > 0) {
        sim_link_feed(PDA_FEAT_MESH, f, n);
    }
}

static void send_nodes(void)
{
    uint8_t p[64];
    for (int i = 0; i < NODE_N; i++) {
        mesh_node_t n = s_nodes[i];
        n.last_heard = (uint32_t)(hal_rtc_get() - 120 - i * 4000);
        out(MESH_NODE, ++s_seq, p, mesh_pack_node(&n, p));
    }
    p[0] = (uint8_t)NODE_N;
    p[1] = 0;
    out(MESH_NODES_END, ++s_seq, p, 2);
}

static void handle(void)
{
    uint8_t p[MESH_PAYLOAD_MAX];
    switch (s_rx.type) {
    case MESH_HELLO:
        if (!s_silent) {
            out(MESH_INFO, s_rx.seq, p, mesh_pack_info(&s_info, p));
        }
        break;
    case MESH_GET_NODES:
        if (!s_silent) {
            send_nodes();
        }
        break;
    case MESH_SEND_TEXT: {
        uint8_t ch;
        bool want_ack;
        if (!mesh_unpack_send(s_rx.payload, s_rx.len, &s_last_to, &ch, &want_ack, s_last_sent,
                              sizeof(s_last_sent))) {
            p[0] = 1;
            out(MESH_ERROR, s_rx.seq, p, 1);
            break;
        }
        s_sent_n++;
        uint32_t id = s_next_id++;
        out(MESH_ACCEPTED, s_rx.seq, p, mesh_pack_u32(id, p));
        if (want_ack) { /* a direct message: the other node answers (or not) */
            mesh_pack_u32(id, p);
            p[4] = (uint8_t)s_ack_status;
            out(MESH_DELIVERY, ++s_seq, p, 5);
        }
        break;
    }
    case MESH_GOT: {
        uint32_t id = s_rx.len >= 4 ? mesh_get_u32(s_rx.payload) : 0;
        for (int i = 0; i < s_queue_n; i++) {
            if (s_queue[i].id == id) {
                memmove(&s_queue[i], &s_queue[i + 1],
                        (size_t)(s_queue_n - i - 1) * sizeof(s_queue[0]));
                s_queue_n--;
                break;
            }
        }
        break;
    }
    default:
        p[0] = 1;
        out(MESH_ERROR, s_rx.seq, p, 1);
        break;
    }
}

void sim_mesh_plugged(bool on)
{
    s_on = on;
    s_queue_n = 0;
    s_sent_n = 0;
    s_last_sent[0] = '\0';
    mesh_rx_init(&s_rx);
}

void sim_mesh_set(bool silent, int ack_status)
{
    s_silent = silent;
    s_ack_status = ack_status;
}

void sim_mesh_from_pda(const uint8_t *data, int len)
{
    if (!s_on) {
        return;
    }
    for (int i = 0; i < len; i++) {
        if (mesh_rx_byte(&s_rx, data[i])) {
            handle();
        }
    }
}

static void send_text(const mesh_text_t *t)
{
    uint8_t p[MESH_PAYLOAD_MAX];
    out(MESH_TEXT, ++s_seq, p, mesh_pack_text(t, p));
}

/* A node sends a text: from = a node's short name; dm = to this PDA, else to everyone. */
bool sim_mesh_text(const char *from, bool dm, const char *text)
{
    if (!s_on || s_queue_n == QUEUE) {
        return false;
    }
    int i = 0;
    while (i < NODE_N && strcmp(s_nodes[i].short_name, from) != 0) {
        i++;
    }
    if (i == NODE_N) {
        return false;
    }
    mesh_text_t *t = &s_queue[s_queue_n++];
    memset(t, 0, sizeof(*t));
    t->id = s_next_id++;
    t->from = s_nodes[i].num;
    t->to = dm ? s_info.num : MESH_BROADCAST;
    t->time = (uint32_t)hal_rtc_get();
    t->snr = s_nodes[i].snr;
    snprintf(t->text, sizeof(t->text), "%s", text);
    send_text(t);
    return true;
}

void sim_mesh_resend(void) /* the module's 2-second retransmission of unanswered texts */
{
    for (int i = 0; i < s_queue_n; i++) {
        send_text(&s_queue[i]);
    }
}

int sim_mesh_waiting(void)
{
    return s_queue_n;
}

const char *sim_mesh_last_sent(uint32_t *to, int *count)
{
    *to = s_last_to;
    *count = s_sent_n;
    return s_last_sent;
}

void sim_mesh_garbage(void) /* line noise: bytes that are not a frame, and a broken one */
{
    static const uint8_t junk[] = {0x00, 0x13, 0xAA, 0xFF, 0x7F, 0xAA, 0x05, 0x00,
                                   0x90, 0x01, 0x02, 0x03, 0x04, 0x99, 0x98};
    sim_link_feed(PDA_FEAT_MESH, junk, sizeof(junk));
}
