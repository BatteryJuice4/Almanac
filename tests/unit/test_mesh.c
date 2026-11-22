/* test_mesh.c — the Meshtastic bridge protocol (os/mesh_proto.c, docs/meshtastic.md). */

#include <string.h>

#include "os/mesh.h"
#include "os/mesh_proto.h"
#include "test.h"

static int feed(mesh_rx_t *rx, const uint8_t *b, int n, int *frames)
{
    int last = -1;
    for (int i = 0; i < n; i++) {
        if (mesh_rx_byte(rx, b[i])) {
            (*frames)++;
            last = rx->type;
        }
    }
    return last;
}

int main(void)
{
    /* CRC-16/CCITT-FALSE check value */
    CHECK_EQ(mesh_crc16((const uint8_t *)"123456789", 9), 0x29B1);

    /* A frame round trip */
    uint8_t f[MESH_FRAME_MAX], p[MESH_PAYLOAD_MAX];
    mesh_text_t t = {.id = 0x8A3F12C0,
                     .from = 0x0A11CE01,
                     .to = MESH_BROADCAST,
                     .channel = 0,
                     .time = 1795000000,
                     .snr = -7};
    strcpy(t.text, "Hello\tmesh\n2nd line");
    int n = mesh_frame(MESH_TEXT, 9, p, mesh_pack_text(&t, p), f);
    CHECK(n > 7);
    CHECK_EQ(f[0], MESH_SYNC);
    mesh_rx_t rx;
    mesh_rx_init(&rx);
    int frames = 0;
    CHECK_EQ(feed(&rx, f, n, &frames), MESH_TEXT);
    CHECK_EQ(frames, 1);
    CHECK_EQ(rx.seq, 9);
    mesh_text_t r;
    CHECK(mesh_unpack_text(rx.payload, rx.len, &r));
    CHECK(r.id == t.id && r.from == t.from && r.to == MESH_BROADCAST);
    CHECK(r.time == t.time);
    CHECK_EQ(r.snr, -7);
    CHECK(!strcmp(r.text, "Hello mesh\n2nd line")); /* tab -> space, newline kept */

    /* Noise before, a broken frame, then a good one: only the good one comes out. */
    uint8_t stream[3 * MESH_FRAME_MAX];
    int s = 0;
    stream[s++] = 0x00;
    stream[s++] = 0xAA; /* a sync with an impossible length */
    stream[s++] = 0xFF;
    stream[s++] = 0xFF;
    memcpy(stream + s, f, (size_t)n);
    stream[s + 6] ^= 0x01; /* corrupt the copy: CRC fails */
    s += n;
    memcpy(stream + s, f, (size_t)n);
    s += n;
    mesh_rx_init(&rx);
    frames = 0;
    CHECK_EQ(feed(&rx, stream, s, &frames), MESH_TEXT);
    CHECK_EQ(frames, 1);
    CHECK(rx.bad >= 2);

    /* Byte at a time, split across reads, with an empty payload */
    n = mesh_frame(MESH_GET_NODES, 3, NULL, 0, f);
    CHECK_EQ(n, 7);
    mesh_rx_init(&rx);
    frames = 0;
    for (int i = 0; i < n; i++) {
        feed(&rx, f + i, 1, &frames);
    }
    CHECK_EQ(frames, 1);
    CHECK_EQ(rx.len, 0);
    CHECK_EQ(mesh_frame(MESH_TEXT, 0, p, MESH_PAYLOAD_MAX + 1, f), -1);

    /* INFO and NODE: fixed fields, names cut to their size */
    mesh_info_t in = {.version = 1,
                      .num = 0xA1B2C3D4,
                      .short_name = "PDA1",
                      .long_name = "Pico PDA Radio",
                      .firmware = "2.6.11",
                      .channel = "LongFast",
                      .region = 3};
    mesh_info_t io;
    CHECK(mesh_unpack_info(p, mesh_pack_info(&in, p), &io));
    CHECK(io.num == in.num && io.region == 3);
    CHECK(!strcmp(io.short_name, "PDA1") && !strcmp(io.long_name, "Pico PDA Radio"));
    CHECK(!strcmp(io.channel, "LongFast") && !strcmp(io.firmware, "2.6.11"));
    CHECK(!mesh_unpack_info(p, 10, &io));
    mesh_node_t nd = {0x07B07003, "TBOT", "", 1795000000, -11, 3, 54}, no;
    memset(nd.long_name, 'x', 40); /* a full 40-byte name: no NUL on the wire */
    CHECK(mesh_unpack_node(p, mesh_pack_node(&nd, p), &no));
    CHECK_EQ((int)strlen(no.long_name), 40);
    CHECK(no.last_heard == nd.last_heard && no.snr == -11 && no.hops == 3 && no.battery == 54);

    /* SEND_TEXT: a long text is cut to 200 bytes */
    char big[300];
    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    uint32_t to;
    uint8_t ch;
    bool ack;
    char text[MESH_TEXT_MAX + 1];
    n = mesh_pack_send(0x0A11CE01, 0, true, big, p);
    CHECK_EQ(n, 6 + MESH_TEXT_MAX);
    CHECK(mesh_unpack_send(p, n, &to, &ch, &ack, text, sizeof(text)));
    CHECK(to == 0x0A11CE01 && ack && ch == 0);
    CHECK_EQ((int)strlen(text), MESH_TEXT_MAX);

    /* Log ids */
    char id[12];
    uint32_t v;
    mesh_node_id(0x0A11CE01, id);
    CHECK(!strcmp(id, "!0a11ce01"));
    CHECK(mesh_parse_id(id, &v) && v == 0x0A11CE01);
    mesh_node_id(MESH_BROADCAST, id);
    CHECK(!strcmp(id, "^all"));
    CHECK(mesh_parse_id(id, &v) && v == MESH_BROADCAST);
    CHECK(mesh_parse_id("8a3f12c0", &v) && v == 0x8A3F12C0);
    CHECK(!mesh_parse_id("!123456789", &v));
    CHECK(!mesh_parse_id("!zz", &v));
    CHECK(!mesh_parse_id("", &v));
    TEST_MAIN_END();
}
