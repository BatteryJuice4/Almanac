/*
 * cam_proto.c — the camera module's link (cam_proto.h, docs/camera.md).
 */
#include "os/cam_proto.h"

#include <string.h>

uint16_t cam_crc16(const uint8_t *data, int len)
{
    uint16_t crc = 0xFFFF; /* CRC-16/CCITT-FALSE */
    for (int i = 0; i < len; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

void cam_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

void cam_put32(uint8_t *p, uint32_t v)
{
    cam_put16(p, (uint16_t)v);
    cam_put16(p + 2, (uint16_t)(v >> 16));
}

uint16_t cam_get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

uint32_t cam_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int cam_frame(uint8_t type, uint8_t seq, const uint8_t *payload, int len, uint8_t *out)
{
    if (len < 0 || len > CAM_PAYLOAD_MAX)
        return -1;
    out[0] = CAM_SYNC;
    cam_put16(out + 1, (uint16_t)(len + 2));
    out[3] = type;
    out[4] = seq;
    if (len)
        memcpy(out + 5, payload, (size_t)len);
    cam_put16(out + 5 + len, cam_crc16(out + 1, 4 + len));
    return 7 + len;
}

enum { RX_SYNC, RX_BODY };

void cam_rx_init(cam_rx_t *rx)
{
    memset(rx, 0, sizeof(*rx));
}

bool cam_rx_byte(cam_rx_t *rx, uint8_t b)
{
    if (rx->state == RX_SYNC) {
        if (b == CAM_SYNC) {
            rx->state = RX_BODY;
            rx->got = 0;
            rx->need = 2;
        }
        return false;
    }
    rx->buf[rx->got++] = b;
    if (rx->got == 2) {
        int l = rx->buf[0] | rx->buf[1] << 8;
        if (l < 2 || l > CAM_PAYLOAD_MAX + 2) {
            rx->bad++;
            rx->state = b == CAM_SYNC ? RX_BODY : RX_SYNC; /* it may start the real frame */
            rx->got = 0;
            return false;
        }
        rx->need = 2 + l + 2;
        return false;
    }
    if (rx->got < rx->need)
        return false;
    rx->state = RX_SYNC;
    int l = rx->need - 4;
    uint16_t crc = (uint16_t)(rx->buf[2 + l] | rx->buf[3 + l] << 8);
    if (crc != cam_crc16(rx->buf, 2 + l)) {
        rx->bad++;
        return false;
    }
    rx->type = rx->buf[2];
    rx->seq = rx->buf[3];
    rx->payload = rx->buf + 4;
    rx->len = l - 2;
    return true;
}

static int put_str(uint8_t *p, const char *s, int max)
{
    int l = (int)strlen(s);
    if (l > max)
        l = max;
    p[0] = (uint8_t)l;
    memcpy(p + 1, s, (size_t)l);
    return 1 + l;
}

/* A length-prefixed string at p[*at] (len bytes in all) into dst. */
static bool get_str(const uint8_t *p, int len, int *at, char *dst, int cap)
{
    if (*at >= len)
        return false;
    int l = p[*at];
    if (*at + 1 + l > len)
        return false;
    int k = l < cap - 1 ? l : cap - 1;
    memcpy(dst, p + *at + 1, (size_t)k);
    dst[k] = '\0';
    *at += 1 + l;
    return true;
}

int cam_pack_info(const cam_info_t *in, uint8_t *out)
{
    int n = 0;
    out[n++] = in->version;
    n += put_str(out + n, in->sensor, (int)sizeof(in->sensor) - 1);
    n += put_str(out + n, in->firmware, (int)sizeof(in->firmware) - 1);
    cam_put16(out + n, in->max_w);
    cam_put16(out + n + 2, in->max_h);
    return n + 4;
}

bool cam_unpack_info(const uint8_t *p, int len, cam_info_t *out)
{
    memset(out, 0, sizeof(*out));
    if (len < 1)
        return false;
    out->version = p[0];
    int at = 1;
    if (!get_str(p, len, &at, out->sensor, sizeof(out->sensor)) ||
        !get_str(p, len, &at, out->firmware, sizeof(out->firmware)) || at + 4 > len)
        return false;
    out->max_w = cam_get16(p + at);
    out->max_h = cam_get16(p + at + 2);
    return true;
}

int cam_strip_rows(int w)
{
    int stride = (w + 7) / 8;
    return stride ? (CAM_PAYLOAD_MAX - CAM_FRAME_HDR) / stride : 0;
}

int cam_pack_strip(const cam_strip_t *s, uint8_t *out)
{
    int bytes = s->rows * ((s->w + 7) / 8);
    if (CAM_FRAME_HDR + bytes > CAM_PAYLOAD_MAX)
        return -1;
    cam_put16(out, s->frame);
    cam_put16(out + 2, s->y);
    cam_put16(out + 4, s->rows);
    cam_put16(out + 6, s->w);
    cam_put16(out + 8, s->h);
    memcpy(out + CAM_FRAME_HDR, s->bits, (size_t)bytes);
    return CAM_FRAME_HDR + bytes;
}

bool cam_unpack_strip(const uint8_t *p, int len, cam_strip_t *out)
{
    if (len < CAM_FRAME_HDR)
        return false;
    out->frame = cam_get16(p);
    out->y = cam_get16(p + 2);
    out->rows = cam_get16(p + 4);
    out->w = cam_get16(p + 6);
    out->h = cam_get16(p + 8);
    out->bits = p + CAM_FRAME_HDR;
    return out->w > 0 && out->h > 0 && out->rows > 0 && out->y + out->rows <= out->h &&
           len == CAM_FRAME_HDR + out->rows * ((out->w + 7) / 8);
}
