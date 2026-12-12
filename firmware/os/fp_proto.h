/*
 * fp_proto.h — the fingerprint reader's packets (docs/fingerprint.md): the serial protocol
 * of the R503 family of fingerprint modules (the ZhianTec / Hangzhou Grow command set
 * many modules share), written from the module's user manual. Pure code: the PDA's
 * service (os/fprint.c) and the simulator's fake reader (sim/fprint_fake.c) both use it.
 *
 * A packet: 0xEF 0x01, the module's address (4 bytes, 0xFFFFFFFF unless changed), a
 * kind (FP_PID_*), the length of what follows (2 bytes: contents + 2), the contents, and
 * a checksum (2 bytes: the sum of the kind, the length bytes and the contents). All
 * numbers most significant byte first. A command's contents start with its code; an
 * answer's (FP_PID_ACK) with a confirmation code (FP_OK or an FP_E_* error).
 */
#ifndef PDA_OS_FP_PROTO_H
#define PDA_OS_FP_PROTO_H

#include <stdbool.h>
#include <stdint.h>

#define FP_ADDR_DEFAULT 0xFFFFFFFFu
#define FP_CONTENT_MAX  64 /* the most this code sends or takes (the protocol allows more) */
#define FP_PACKET_MAX   (9 + FP_CONTENT_MAX + 2)
#define FP_READY_BYTE   0x55 /* the module sends it once when it has started */

enum { FP_PID_CMD = 0x01, FP_PID_DATA = 0x02, FP_PID_ACK = 0x07, FP_PID_END = 0x08 };

enum {
    FP_GEN_IMG = 0x01,      /* take a picture of the finger: FP_OK or FP_E_NO_FINGER */
    FP_IMG2TZ = 0x02,       /* [buffer 1|2]: the picture's features into a buffer */
    FP_SEARCH = 0x04,       /* [buffer, start u16, count u16] -> [slot u16, score u16] */
    FP_REG_MODEL = 0x05,    /* buffers 1 and 2 into one template (same finger) */
    FP_STORE = 0x06,        /* [buffer, slot u16]: the template into the library */
    FP_DELETE = 0x0C,       /* [slot u16, count u16] */
    FP_EMPTY = 0x0D,        /* the whole library */
    FP_READ_SYS = 0x0F,     /* -> 16 bytes: status, id, library size u16 (at 4), ... */
    FP_WRITE_PAD = 0x18,    /* [page 0..15, 32 bytes]: the notepad, the user's own flash */
    FP_READ_PAD = 0x19,     /* [page] -> 32 bytes */
    FP_TEMPLATE_NUM = 0x1D, /* -> [count u16] */
    FP_READ_INDEX = 0x1F,   /* [page 0..3] -> 32 bytes: a bit per slot, slot 0 = bit 0 */
    FP_AURA_LED = 0x35,     /* [mode, speed, colour, count]: the R503's ring light */
};

enum {
    FP_OK = 0x00,
    FP_E_PACKET = 0x01, /* the packet was damaged */
    FP_E_NO_FINGER = 0x02,
    FP_E_IMAGE = 0x03,     /* the picture failed */
    FP_E_MESSY = 0x06,     /* too messy to find features */
    FP_E_FEW = 0x07,       /* too few features */
    FP_E_NOT_FOUND = 0x09, /* SEARCH: no template matches */
    FP_E_COMBINE = 0x0A,   /* REG_MODEL: the two pictures are not the same finger */
    FP_E_SLOT = 0x0B,      /* the slot is beyond the library */
    FP_E_DELETE = 0x10,
    FP_E_FLASH = 0x18,
    FP_E_PAGE = 0x1C,    /* no such notepad page */
    FP_E_COMMAND = 0x26, /* not a command the module knows (some modules) */
};

/* The ring light's modes and colours (R503). */
enum { FP_LED_BREATHE = 1, FP_LED_FLASH = 2, FP_LED_ON = 3, FP_LED_OFF = 4 };
enum { FP_LED_RED = 1, FP_LED_BLUE = 2, FP_LED_PURPLE = 3 };

#define FP_PAD_LEN 32 /* a notepad page */

typedef struct {
    uint8_t pid;
    uint8_t len; /* contents */
    uint8_t content[FP_CONTENT_MAX];
} fp_packet_t;

/* A packet into out (FP_PACKET_MAX); returns its length, or 0 if len is too long. */
int fp_build(uint32_t addr, uint8_t pid, const uint8_t *content, int len, uint8_t *out);

/* Takes packets off the wire a byte at a time. */
typedef struct {
    uint32_t addr;
    int state, need;
    uint16_t sum, got_sum;
    fp_packet_t p;
    unsigned bad; /* packets thrown away (checksum, length) */
} fp_rx_t;

void fp_rx_init(fp_rx_t *r, uint32_t addr);
/* True when b completes a packet (in r->p). FP_READY_BYTE between packets is reported
 * as a packet of pid 0 and no contents. */
bool fp_rx_byte(fp_rx_t *r, uint8_t b);

static inline uint16_t fp_get16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}
static inline void fp_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

#endif
