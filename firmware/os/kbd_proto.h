/*
 * kbd_proto.h — the keyboard sled's link (docs/keyboard.md): frames and messages. Pure
 * code with no allocation and no OS calls, used by the PDA (os/kbd.c), the simulated sled
 * (sim/kbd_fake.c) and the sled's own firmware (modules/keyboard/).
 *
 * Frames are laid out as the Meshtastic bridge's (docs/meshtastic.md): sync 0xAA, length
 * (2 bytes, little-endian: type + seq + payload), type, seq, payload, CRC-16/CCITT-FALSE
 * over length..payload (little-endian). Payloads are at most KBD_PAYLOAD_MAX bytes.
 */
#ifndef PDA_OS_KBD_PROTO_H
#define PDA_OS_KBD_PROTO_H

#include <stdbool.h>
#include <stdint.h>

#define KBD_PROTO_VERSION 1
#define KBD_SYNC          0xAA
#define KBD_PAYLOAD_MAX   24
#define KBD_FRAME_MAX     (1 + 2 + 2 + KBD_PAYLOAD_MAX + 2)
#define KBD_REPORT_LEN    8   /* a USB HID boot keyboard report */
#define KBD_RESEND_MS     250 /* the sled sends its report again this often while keys are held */
#define KBD_STALE_MS      800 /* the PDA lets go of held keys after this long without one */
#define KBD_FIRMWARE_MAX  16

enum {
    /* PDA -> sled */
    KBD_HELLO = 0x01, /* [version]: the PDA is awake and listening; the sled answers INFO */
    KBD_SLEEP = 0x02, /* the PDA turns off: the next key pulls INT to wake it, and is not typed */
    KBD_LEDS = 0x03,  /* [bits]: KBD_LED_* */
    /* sled -> PDA */
    KBD_INFO = 0x81,   /* [version, layout, keys, firmware (NUL-padded, KBD_FIRMWARE_MAX)] */
    KBD_REPORT = 0x82, /* [8-byte boot report]: modifiers, 0, up to 6 usages */
};

enum { KBD_LED_CAPS = 0x01 };
enum { KBD_LAYOUT_THUMB40 = 1 }; /* modules/keyboard/src/keymap.c */

typedef struct {
    uint8_t version, layout, keys;
    char firmware[KBD_FIRMWARE_MAX + 1];
} kbd_info_t;

uint16_t kbd_crc16(const uint8_t *data, int len);

/* A frame into out (KBD_FRAME_MAX bytes). Returns its length, or -1 if len is wrong. */
int kbd_frame(uint8_t type, uint8_t seq, const uint8_t *payload, int len, uint8_t *out);

/* Streaming decoder: true when a whole, intact frame is in type/seq/payload/len. */
typedef struct {
    uint8_t state, got, need;
    uint8_t buf[2 + 2 + KBD_PAYLOAD_MAX + 2];
    uint8_t type, seq;
    const uint8_t *payload;
    int len;
    unsigned bad; /* frames dropped (CRC, length) */
} kbd_rx_t;
void kbd_rx_init(kbd_rx_t *rx);
bool kbd_rx_byte(kbd_rx_t *rx, uint8_t b);

int kbd_pack_info(const kbd_info_t *in, uint8_t *out); /* KBD_PAYLOAD_MAX bytes */
bool kbd_unpack_info(const uint8_t *p, int len, kbd_info_t *out);

#endif /* PDA_OS_KBD_PROTO_H */
