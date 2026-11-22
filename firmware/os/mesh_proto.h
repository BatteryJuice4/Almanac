/*
 * mesh_proto.h — frames and messages of the Meshtastic module's UART bridge
 * (docs/meshtastic.md). Pure code: the PDA (os/mesh.c) and the simulated module use it.
 */
#ifndef PDA_OS_MESH_PROTO_H
#define PDA_OS_MESH_PROTO_H

#include <stdbool.h>
#include <stdint.h>

#define MESH_PROTO_VERSION 1
#define MESH_SYNC          0xAA
#define MESH_PAYLOAD_MAX   512
#define MESH_FRAME_MAX     (1 + 2 + 2 + MESH_PAYLOAD_MAX + 2)
#define MESH_TEXT_MAX      200
#define MESH_BROADCAST     0xFFFFFFFFu

enum {
    MESH_HELLO = 0x01,
    MESH_SEND_TEXT = 0x02,
    MESH_GET_NODES = 0x03,
    MESH_GOT = 0x10,
    MESH_INFO = 0x81,
    MESH_ACCEPTED = 0x82,
    MESH_NODE = 0x83,
    MESH_DELIVERY = 0x84,
    MESH_NODES_END = 0x85,
    MESH_TEXT = 0x90,
    MESH_NODE_UPDATE = 0x91,
    MESH_ERROR = 0xFF,
};
enum { MESH_DELIVERED = 0, MESH_NO_ACK = 1, MESH_FAILED = 2 };

typedef struct {
    uint8_t version;
    uint32_t num;
    char short_name[5];
    char long_name[41];
    char firmware[17];
    char channel[13];
    uint8_t region;
} mesh_info_t;

typedef struct {
    uint32_t num;
    char short_name[5];
    char long_name[41];
    uint32_t last_heard;
    int8_t snr;
    uint8_t hops, battery;
} mesh_node_t;

typedef struct {
    uint32_t id, from, to;
    uint8_t channel;
    uint32_t time;
    int8_t snr;
    char text[MESH_TEXT_MAX + 1];
} mesh_text_t;

uint16_t mesh_crc16(const uint8_t *data, int len);

/* Builds a frame into out (MESH_FRAME_MAX bytes). Returns its length, or -1. */
int mesh_frame(uint8_t type, uint8_t seq, const uint8_t *payload, int len, uint8_t *out);

/* Streaming decoder: feed bytes; true when a whole, intact frame is in type/seq/payload. */
typedef struct {
    int state, need, got;
    uint8_t buf[2 + 2 + MESH_PAYLOAD_MAX + 2];
    uint8_t type, seq;
    const uint8_t *payload;
    int len;
    unsigned bad; /* frames dropped (CRC, length) */
} mesh_rx_t;
void mesh_rx_init(mesh_rx_t *rx);
bool mesh_rx_byte(mesh_rx_t *rx, uint8_t b);

/* Payloads. The pack functions return the payload length; unpack returns false if short. */
int mesh_pack_info(const mesh_info_t *in, uint8_t *out);
bool mesh_unpack_info(const uint8_t *p, int len, mesh_info_t *out);
int mesh_pack_node(const mesh_node_t *in, uint8_t *out);
bool mesh_unpack_node(const uint8_t *p, int len, mesh_node_t *out);
int mesh_pack_text(const mesh_text_t *in, uint8_t *out);
bool mesh_unpack_text(const uint8_t *p, int len, mesh_text_t *out);
/* SEND_TEXT: to, channel, want_ack, text */
int mesh_pack_send(uint32_t to, uint8_t channel, bool want_ack, const char *text, uint8_t *out);
bool mesh_unpack_send(const uint8_t *p, int len, uint32_t *to, uint8_t *channel, bool *want_ack,
                      char *text, int cap);
int mesh_pack_u32(uint32_t v, uint8_t *out);
uint32_t mesh_get_u32(const uint8_t *p);

#endif
