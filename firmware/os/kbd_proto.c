/*
 * kbd_proto.c — the keyboard sled's link (kbd_proto.h, docs/keyboard.md).
 */
#include "os/kbd_proto.h"

#include <string.h>

uint16_t kbd_crc16(const uint8_t *data, int len)
{
    uint16_t crc = 0xFFFF; /* CRC-16/CCITT-FALSE, as the other module links */
    for (int i = 0; i < len; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

int kbd_frame(uint8_t type, uint8_t seq, const uint8_t *payload, int len, uint8_t *out)
{
    if (len < 0 || len > KBD_PAYLOAD_MAX || (len && !payload)) {
        return -1;
    }
    out[0] = KBD_SYNC;
    out[1] = (uint8_t)(len + 2);
    out[2] = 0;
    out[3] = type;
    out[4] = seq;
    if (len) {
        memcpy(out + 5, payload, (size_t)len);
    }
    uint16_t crc = kbd_crc16(out + 1, 4 + len);
    out[5 + len] = (uint8_t)crc;
    out[6 + len] = (uint8_t)(crc >> 8);
    return 7 + len;
}

enum { RX_SYNC, RX_BODY };

void kbd_rx_init(kbd_rx_t *rx)
{
    memset(rx, 0, sizeof(*rx));
}

/* Starts over; the byte that broke a frame may begin the next one. */
static void restart(kbd_rx_t *rx, uint8_t b)
{
    rx->state = b == KBD_SYNC ? RX_BODY : RX_SYNC;
    rx->got = 0;
}

bool kbd_rx_byte(kbd_rx_t *rx, uint8_t b)
{
    if (rx->state == RX_SYNC) {
        restart(rx, b);
        return false;
    }
    rx->buf[rx->got++] = b;
    if (rx->got == 2) {
        int l = rx->buf[0] | rx->buf[1] << 8;
        if (l < 2 || l > KBD_PAYLOAD_MAX + 2) {
            rx->bad++;
            restart(rx, b);
            return false;
        }
        rx->need = (uint8_t)(2 + l + 2);
        return false;
    }
    if (rx->got < 2 || rx->got < rx->need) {
        return false;
    }
    rx->state = RX_SYNC;
    int l = rx->need - 4; /* type + seq + payload */
    uint16_t crc = (uint16_t)(rx->buf[2 + l] | rx->buf[3 + l] << 8);
    if (crc != kbd_crc16(rx->buf, 2 + l)) {
        rx->bad++;
        return false;
    }
    rx->type = rx->buf[2];
    rx->seq = rx->buf[3];
    rx->payload = rx->buf + 4;
    rx->len = l - 2;
    return true;
}

#define INFO_LEN (3 + KBD_FIRMWARE_MAX)

int kbd_pack_info(const kbd_info_t *in, uint8_t *out)
{
    out[0] = in->version;
    out[1] = in->layout;
    out[2] = in->keys;
    memset(out + 3, 0, KBD_FIRMWARE_MAX);
    size_t n = strlen(in->firmware);
    memcpy(out + 3, in->firmware, n < KBD_FIRMWARE_MAX ? n : KBD_FIRMWARE_MAX);
    return INFO_LEN;
}

bool kbd_unpack_info(const uint8_t *p, int len, kbd_info_t *out)
{
    if (len < INFO_LEN) {
        return false;
    }
    out->version = p[0];
    out->layout = p[1];
    out->keys = p[2];
    int i = 0;
    for (; i < KBD_FIRMWARE_MAX && p[3 + i]; i++) {
        out->firmware[i] = p[3 + i] < 0x20 || p[3 + i] > 0x7E ? '?' : (char)p[3 + i];
    }
    out->firmware[i] = '\0';
    return true;
}
