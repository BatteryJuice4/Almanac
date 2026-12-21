/*
 * cam_proto.h — the camera module's link (docs/camera.md): frames and payloads. Pure
 * code, used by the PDA (os/camera.c) and the simulated module (sim/camera_fake.c).
 * Frames are laid out as the Meshtastic bridge's (sync, length, type, seq, payload,
 * CRC-16) with payloads up to CAM_PAYLOAD_MAX.
 */
#ifndef PDA_OS_CAM_PROTO_H
#define PDA_OS_CAM_PROTO_H

#include <stdbool.h>
#include <stdint.h>

#define CAM_PROTO_VERSION 1
#define CAM_SYNC          0xAA
#define CAM_PAYLOAD_MAX   1000
#define CAM_FRAME_MAX     (1 + 2 + 2 + CAM_PAYLOAD_MAX + 2)
#define CAM_PHOTO_CHUNK   990  /* JPEG bytes in one PHOTO_DATA */
#define CAM_FRAME_HDR     10   /* FRAME's fields before the rows */
#define CAM_CODE_MAX      4096 /* a decoded code's text */
#define CAM_RESEND_MS     500

enum {
    CAM_HELLO = 0x01,
    CAM_PREVIEW = 0x02,
    CAM_CAPTURE = 0x03,
    CAM_SCAN = 0x04,
    CAM_ACK = 0x05,
    CAM_INFO = 0x81,
    CAM_FRAME = 0x82,
    CAM_PHOTO_BEGIN = 0x83,
    CAM_PHOTO_DATA = 0x84,
    CAM_PHOTO_END = 0x85,
    CAM_CODE = 0x86,
    CAM_ERROR = 0xFF,
};
enum { CAM_FMT_STOP = 0, CAM_FMT_1BIT = 1 };
enum { CAM_SYM_QR = 1, CAM_SYM_EAN13 = 2, CAM_SYM_CODE128 = 3, CAM_SYM_EAN8 = 4 };
enum { CAM_ERR_CAMERA = 1, CAM_ERR_PHOTO = 2, CAM_ERR_REQUEST = 3 };

typedef struct {
    uint8_t version;
    char sensor[24];
    char firmware[24];
    uint16_t max_w, max_h;
} cam_info_t;

typedef struct {
    uint16_t frame, y, rows, w, h;
    const uint8_t *bits; /* rows * ((w + 7) / 8) bytes */
} cam_strip_t;

uint16_t cam_crc16(const uint8_t *data, int len);

/* A frame into out (CAM_FRAME_MAX bytes). Returns its length, or -1. */
int cam_frame(uint8_t type, uint8_t seq, const uint8_t *payload, int len, uint8_t *out);

/* Streaming decoder: true when a whole, intact frame is in type/seq/payload/len. */
typedef struct {
    int state, need, got;
    uint8_t buf[2 + 2 + CAM_PAYLOAD_MAX + 2];
    uint8_t type, seq;
    const uint8_t *payload;
    int len;
    unsigned bad; /* frames dropped (CRC, length) */
} cam_rx_t;
void cam_rx_init(cam_rx_t *rx);
bool cam_rx_byte(cam_rx_t *rx, uint8_t b);

/* Payloads: pack returns the length; unpack returns false if it is short or wrong. */
void cam_put16(uint8_t *p, uint16_t v);
void cam_put32(uint8_t *p, uint32_t v);
uint16_t cam_get16(const uint8_t *p);
uint32_t cam_get32(const uint8_t *p);
int cam_pack_info(const cam_info_t *in, uint8_t *out);
bool cam_unpack_info(const uint8_t *p, int len, cam_info_t *out);
/* The rows of a frame that fit one FRAME message, from y. */
int cam_strip_rows(int w);
int cam_pack_strip(const cam_strip_t *s, uint8_t *out);
bool cam_unpack_strip(const uint8_t *p, int len, cam_strip_t *out);

#endif
