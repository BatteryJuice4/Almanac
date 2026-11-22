#include "os/mesh_proto.h"

#include <string.h>

uint16_t mesh_crc16(const uint8_t *data, int len)
{
    uint16_t crc = 0xFFFF; /* CRC-16/CCITT-FALSE */
    for (int i = 0; i < len; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

int mesh_pack_u32(uint32_t v, uint8_t *p)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
    return 4;
}

uint32_t mesh_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int mesh_frame(uint8_t type, uint8_t seq, const uint8_t *payload, int len, uint8_t *out)
{
    if (len < 0 || len > MESH_PAYLOAD_MAX) {
        return -1;
    }
    out[0] = MESH_SYNC;
    put16(out + 1, (uint16_t)(len + 2));
    out[3] = type;
    out[4] = seq;
    if (len) {
        memcpy(out + 5, payload, (size_t)len);
    }
    put16(out + 5 + len, mesh_crc16(out + 1, 4 + len));
    return 7 + len;
}

/* Decoder states */
enum { RX_SYNC, RX_BODY };

void mesh_rx_init(mesh_rx_t *rx)
{
    memset(rx, 0, sizeof(*rx));
}

bool mesh_rx_byte(mesh_rx_t *rx, uint8_t b)
{
    if (rx->state == RX_SYNC) {
        if (b == MESH_SYNC) {
            rx->state = RX_BODY;
            rx->got = 0;
            rx->need = 2; /* the length first */
        }
        return false;
    }
    rx->buf[rx->got++] = b;
    if (rx->got == 2) {
        int l = rx->buf[0] | rx->buf[1] << 8;
        if (l < 2 || l > MESH_PAYLOAD_MAX + 2) {
            rx->bad++;
            rx->state = RX_SYNC;
            if (b == MESH_SYNC) { /* the byte may start the real frame */
                rx->state = RX_BODY;
                rx->got = 0;
            }
            return false;
        }
        rx->need = 2 + l + 2;
        return false;
    }
    if (rx->got < rx->need) {
        return false;
    }
    rx->state = RX_SYNC;
    int l = rx->need - 4;
    uint16_t crc = (uint16_t)(rx->buf[2 + l] | rx->buf[3 + l] << 8);
    if (crc != mesh_crc16(rx->buf, 2 + l)) {
        rx->bad++;
        return false;
    }
    rx->type = rx->buf[2];
    rx->seq = rx->buf[3];
    rx->payload = rx->buf + 4;
    rx->len = l - 2;
    return true;
}

/* NUL-padded fixed string fields */
static void put_str(uint8_t *p, const char *s, int n)
{
    memset(p, 0, (size_t)n);
    int l = (int)strlen(s);
    memcpy(p, s, (size_t)(l < n ? l : n));
}

static void get_str(char *dst, const uint8_t *p, int n)
{
    int i = 0;
    for (; i < n && p[i]; i++) {
        dst[i] = p[i] < 0x20 ? ' ' : (char)p[i];
    }
    dst[i] = '\0';
}

/* Text at the end of a payload: control characters except newline become spaces. */
static void get_text(char *dst, int cap, const uint8_t *p, int n)
{
    if (n > cap - 1) {
        n = cap - 1;
    }
    for (int i = 0; i < n; i++) {
        dst[i] = (p[i] < 0x20 && p[i] != '\n') ? ' ' : (char)p[i];
    }
    dst[n] = '\0';
}

#define INFO_LEN (1 + 4 + 5 + 40 + 16 + 12 + 1)

int mesh_pack_info(const mesh_info_t *in, uint8_t *o)
{
    o[0] = in->version;
    mesh_pack_u32(in->num, o + 1);
    put_str(o + 5, in->short_name, 4 + 1);
    put_str(o + 10, in->long_name, 40);
    put_str(o + 50, in->firmware, 16);
    put_str(o + 66, in->channel, 12);
    o[78] = in->region;
    return INFO_LEN;
}

bool mesh_unpack_info(const uint8_t *p, int len, mesh_info_t *out)
{
    if (len < INFO_LEN) {
        return false;
    }
    out->version = p[0];
    out->num = mesh_get_u32(p + 1);
    get_str(out->short_name, p + 5, 4); /* 5 bytes, at most 4 shown (Meshtastic's limit) */
    get_str(out->long_name, p + 10, 40);
    get_str(out->firmware, p + 50, 16);
    get_str(out->channel, p + 66, 12);
    out->region = p[78];
    return true;
}

#define NODE_LEN (4 + 5 + 40 + 4 + 1 + 1 + 1)

int mesh_pack_node(const mesh_node_t *in, uint8_t *o)
{
    mesh_pack_u32(in->num, o);
    put_str(o + 4, in->short_name, 5);
    put_str(o + 9, in->long_name, 40);
    mesh_pack_u32(in->last_heard, o + 49);
    o[53] = (uint8_t)in->snr;
    o[54] = in->hops;
    o[55] = in->battery;
    return NODE_LEN;
}

bool mesh_unpack_node(const uint8_t *p, int len, mesh_node_t *out)
{
    if (len < NODE_LEN) {
        return false;
    }
    out->num = mesh_get_u32(p);
    get_str(out->short_name, p + 4, 4);
    get_str(out->long_name, p + 9, 40);
    out->last_heard = mesh_get_u32(p + 49);
    out->snr = (int8_t)p[53];
    out->hops = p[54];
    out->battery = p[55];
    return true;
}

#define TEXT_HEAD (4 + 4 + 4 + 1 + 4 + 1)

int mesh_pack_text(const mesh_text_t *in, uint8_t *o)
{
    mesh_pack_u32(in->id, o);
    mesh_pack_u32(in->from, o + 4);
    mesh_pack_u32(in->to, o + 8);
    o[12] = in->channel;
    mesh_pack_u32(in->time, o + 13);
    o[17] = (uint8_t)in->snr;
    int n = (int)strlen(in->text);
    n = n > MESH_TEXT_MAX ? MESH_TEXT_MAX : n;
    memcpy(o + TEXT_HEAD, in->text, (size_t)n);
    return TEXT_HEAD + n;
}

bool mesh_unpack_text(const uint8_t *p, int len, mesh_text_t *out)
{
    if (len < TEXT_HEAD) {
        return false;
    }
    out->id = mesh_get_u32(p);
    out->from = mesh_get_u32(p + 4);
    out->to = mesh_get_u32(p + 8);
    out->channel = p[12];
    out->time = mesh_get_u32(p + 13);
    out->snr = (int8_t)p[17];
    get_text(out->text, sizeof(out->text), p + TEXT_HEAD, len - TEXT_HEAD);
    return true;
}

int mesh_pack_send(uint32_t to, uint8_t channel, bool want_ack, const char *text, uint8_t *o)
{
    mesh_pack_u32(to, o);
    o[4] = channel;
    o[5] = want_ack;
    int n = (int)strlen(text);
    n = n > MESH_TEXT_MAX ? MESH_TEXT_MAX : n;
    memcpy(o + 6, text, (size_t)n);
    return 6 + n;
}

bool mesh_unpack_send(const uint8_t *p, int len, uint32_t *to, uint8_t *channel, bool *want_ack,
                      char *text, int cap)
{
    if (len < 6) {
        return false;
    }
    *to = mesh_get_u32(p);
    *channel = p[4];
    *want_ack = p[5] != 0;
    get_text(text, cap, p + 6, len - 6);
    return true;
}
