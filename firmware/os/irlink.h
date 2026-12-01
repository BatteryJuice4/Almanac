/*
 * irlink.h — beaming between Almanacs over infrared (IrDA SIR): the frame format and the
 * small stop-and-wait protocol on top of it (docs/beam.md, "Infrared").
 *
 * Frames use IrDA's SIR wrapping: BOF 0xC0, the payload with 0xC0/0xC1/0x7D escaped
 * (0x7D, then the byte XOR 0x20), a 16-bit FCS (IrLAP's CRC: the X.25 CRC-16, sent low
 * byte first), EOF 0xC1. The payload is ours (not IrLAP/IrOBEX): a version byte, a type
 * and its fields. Half duplex: one side talks, the other answers.
 *
 *   Sender                                  Receiver (listening while it is on)
 *   P probe + name, every IRLINK_PROBE_MS → R ready + largest beam + name  (B busy + name)
 *   S start: length, CRC-32              → A ack 0xFF  (B busy, T too big)
 *   D data: chunk number, bytes          → A ack n     (repeats are acked again)
 *   ... after the last chunk the receiver checks the CRC-32: A, or N if it is wrong.
 *
 * An instance holds one side's state, so the device and the simulator's fake Almanac
 * (and the unit test's two ends) run the same code. No timers or hardware: the caller
 * passes received bytes and the time, and sends what the tx callback gives it.
 */
#ifndef PDA_OS_IRLINK_H
#define PDA_OS_IRLINK_H

#include <stdbool.h>
#include <stdint.h>

#define IRLINK_VERSION   1
#define IRLINK_NAME_MAX  32
#define IRLINK_CHUNK     384                /* data bytes per frame: ~35 ms at 115.2 kbit/s */
#define IRLINK_FRAME_MAX (IRLINK_CHUNK + 8) /* largest payload */
#define IRLINK_WIRE_MAX  (2 * (IRLINK_FRAME_MAX + 2) + 4) /* worst-case wrapped frame */
#define IRLINK_PROBE_MS  250  /* a sender looks for a receiver this often */
#define IRLINK_ACK_MS    150  /* time to wait for an answer before sending again */
#define IRLINK_TRIES     6    /* sends of one frame before giving up */
#define IRLINK_IDLE_MS   1000 /* a receiver drops a beam that stops part way */

/* The FCS (CRC-16/X.25) of data. */
uint16_t irlink_fcs(const uint8_t *data, int len);
/* Wraps a payload into out (cap >= IRLINK_WIRE_MAX is always enough); returns the length,
 * or -1 if it does not fit. */
int irlink_wrap(const uint8_t *payload, int len, uint8_t *out, int cap);

typedef void (*irlink_tx_fn)(void *ctx, const uint8_t *wire, int len);

typedef enum {
    IRL_NONE = 0,
    IRL_PEER,     /* sender: a receiver answered (irlink_peer()); sending starts */
    IRL_SENT,     /* sender: the receiver has the whole beam */
    IRL_BUSY,     /* sender: the receiver holds another beam */
    IRL_TOO_BIG,  /* sender: the receiver cannot take this much */
    IRL_FAILED,   /* sender: the receiver stopped answering, or the beam arrived damaged */
    IRL_RECEIVED, /* receiver: a beam is in the buffer (irlink_received()) */
} irlink_ev_t;

typedef enum { IRLINK_IDLE, IRLINK_LISTEN, IRLINK_SEND } irlink_mode_t;

typedef struct {
    irlink_tx_fn tx;
    void *ctx;
    uint8_t *buf; /* the beam: sent from, or received into */
    int cap;
    char name[IRLINK_NAME_MAX + 1];
    irlink_mode_t mode;
    /* unwrapping */
    uint8_t rx[IRLINK_FRAME_MAX + 2];
    int rxn;
    bool in_frame, esc, overrun;
    /* sending */
    int len, chunk, tries;
    uint32_t crc, due;
    bool started, waiting;
    char peer[IRLINK_NAME_MAX + 1];
    /* receiving */
    int got, expect_len, expect_chunk;
    uint32_t expect_crc, last_rx;
    bool receiving, holding;
    bool refuse; /* set by the owner: answer senders "busy" (another beam is offered), new
                    ones at once and one under way instead of its last ack */
} irlink_t;

void irlink_init(irlink_t *l, irlink_tx_fn tx, void *ctx, uint8_t *buf, int cap, const char *name);
void irlink_set_name(irlink_t *l, const char *name);
/* Receive beams (true) or not. Ignored while sending. */
void irlink_listen(irlink_t *l, bool on);
/* Starts sending the len bytes in buf: probes until a receiver answers. */
void irlink_send(irlink_t *l, int len, uint32_t now);
/* Stops sending; the link is then idle (call irlink_listen() to receive again). */
void irlink_stop(irlink_t *l);
/* Received bytes (any amount, any boundaries). Returns an event, or IRL_NONE. */
irlink_ev_t irlink_feed(irlink_t *l, const uint8_t *data, int n, uint32_t now);
/* Timeouts and probes; call when irlink_due_ms() says. Returns an event, or IRL_NONE. */
irlink_ev_t irlink_tick(irlink_t *l, uint32_t now);
/* Ms until irlink_tick() has something to do, or -1. */
int irlink_due_ms(const irlink_t *l, uint32_t now);
/* The receiver that answered (sender). */
const char *irlink_peer(const irlink_t *l);
/* The beam received: its length (buf holds it), or 0. It is held (later senders are told
 * "busy") until irlink_release(). */
int irlink_received(const irlink_t *l);
const char *irlink_from(const irlink_t *l); /* who sent it (from its probe) */
void irlink_release(irlink_t *l);

#endif /* PDA_OS_IRLINK_H */
