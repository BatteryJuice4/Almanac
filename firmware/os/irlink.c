/*
 * irlink.c — the infrared beam link (irlink.h).
 */
#include "os/irlink.h"

#include <string.h>

#include "os/crc32.h"

#define BOF  0xC0
#define EOF_ 0xC1
#define CE   0x7D

enum {
    T_PROBE = 'P',
    T_READY = 'R',
    T_START = 'S',
    T_DATA = 'D',
    T_ACK = 'A',
    T_BUSY = 'B',
    T_TOOBIG = 'T',
    T_NAK = 'N'
};
#define START_SEQ 0xFF

uint16_t irlink_fcs(const uint8_t *data, int len)
{
    uint16_t c = 0xFFFF;
    for (int i = 0; i < len; i++) {
        c ^= data[i];
        for (int b = 0; b < 8; b++) {
            c = (c & 1) ? (uint16_t)((c >> 1) ^ 0x8408) : (uint16_t)(c >> 1);
        }
    }
    return (uint16_t)~c;
}

static int put(uint8_t *out, int cap, int n, uint8_t b)
{
    if (b == BOF || b == EOF_ || b == CE) {
        if (n + 2 > cap) {
            return -1;
        }
        out[n++] = CE;
        out[n++] = (uint8_t)(b ^ 0x20);
        return n;
    }
    if (n + 1 > cap) {
        return -1;
    }
    out[n++] = b;
    return n;
}

int irlink_wrap(const uint8_t *payload, int len, uint8_t *out, int cap)
{
    if (cap < 3) {
        return -1;
    }
    int n = 0;
    out[n++] = BOF; /* an extra BOF: the receiver's start condition is any BOF */
    out[n++] = BOF;
    for (int i = 0; i < len && n >= 0; i++) {
        n = put(out, cap, n, payload[i]);
    }
    uint16_t f = irlink_fcs(payload, len);
    if (n >= 0) {
        n = put(out, cap, n, (uint8_t)f);
    }
    if (n >= 0) {
        n = put(out, cap, n, (uint8_t)(f >> 8));
    }
    if (n < 0 || n + 1 > cap) {
        return -1;
    }
    out[n++] = EOF_;
    return n;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Sends one frame: version, type, then `len` bytes of fields. */
static void send_frame(irlink_t *l, uint8_t type, const uint8_t *fields, int len)
{
    uint8_t p[IRLINK_FRAME_MAX];
    uint8_t w[IRLINK_WIRE_MAX];
    if (len > IRLINK_FRAME_MAX - 2) {
        return;
    }
    p[0] = IRLINK_VERSION;
    p[1] = type;
    if (len > 0) {
        memcpy(p + 2, fields, (size_t)len);
    }
    int n = irlink_wrap(p, len + 2, w, sizeof(w));
    if (n > 0 && l->tx) {
        l->tx(l->ctx, w, n);
    }
}

static void send_name(irlink_t *l, uint8_t type, const uint8_t *pre, int npre)
{
    uint8_t f[4 + IRLINK_NAME_MAX];
    int n = 0;
    if (npre > 0) {
        memcpy(f, pre, (size_t)npre);
        n = npre;
    }
    int k = (int)strlen(l->name);
    memcpy(f + n, l->name, (size_t)k);
    send_frame(l, type, f, n + k);
}

static void send_ack(irlink_t *l, uint8_t seq)
{
    send_frame(l, T_ACK, &seq, 1);
}

static void copy_name(char *dst, const uint8_t *src, int n)
{
    if (n > IRLINK_NAME_MAX) {
        n = IRLINK_NAME_MAX;
    }
    int k = 0;
    for (int i = 0; i < n; i++) {
        dst[k++] = (src[i] >= 0x20 && src[i] != 0x7F) ? (char)src[i] : '?';
    }
    dst[k] = '\0';
}

void irlink_init(irlink_t *l, irlink_tx_fn tx, void *ctx, uint8_t *buf, int cap, const char *name)
{
    memset(l, 0, sizeof(*l));
    l->tx = tx;
    l->ctx = ctx;
    l->buf = buf;
    l->cap = cap;
    irlink_set_name(l, name);
}

void irlink_set_name(irlink_t *l, const char *name)
{
    copy_name(l->name, (const uint8_t *)(name ? name : ""), name ? (int)strlen(name) : 0);
}

void irlink_listen(irlink_t *l, bool on)
{
    if (l->mode == IRLINK_SEND) {
        return;
    }
    l->mode = on ? IRLINK_LISTEN : IRLINK_IDLE;
    l->receiving = false;
}

void irlink_send(irlink_t *l, int len, uint32_t now)
{
    l->mode = IRLINK_SEND;
    l->receiving = false;
    l->len = len;
    l->crc = crc32_update(0, l->buf, len);
    l->started = l->waiting = false;
    l->chunk = 0;
    l->tries = 0;
    l->peer[0] = '\0';
    l->due = now; /* probe at once */
}

void irlink_stop(irlink_t *l)
{
    l->mode = IRLINK_IDLE;
}

static int chunks(int len)
{
    return len == 0 ? 1 : (len + IRLINK_CHUNK - 1) / IRLINK_CHUNK;
}

/* Sender: sends the frame it is at (start, or a data chunk). */
static void send_current(irlink_t *l, uint32_t now)
{
    if (!l->started) {
        uint8_t f[8];
        wr32(f, (uint32_t)l->len);
        wr32(f + 4, l->crc);
        send_frame(l, T_START, f, 8);
    } else {
        uint8_t f[1 + IRLINK_CHUNK];
        int off = l->chunk * IRLINK_CHUNK, n = l->len - off;
        n = n > IRLINK_CHUNK ? IRLINK_CHUNK : n;
        f[0] = (uint8_t)l->chunk;
        memcpy(f + 1, l->buf + off, (size_t)n);
        send_frame(l, T_DATA, f, 1 + n);
    }
    l->waiting = true;
    l->tries++;
    l->due = now + IRLINK_ACK_MS;
}

static irlink_ev_t sender_frame(irlink_t *l, const uint8_t *p, int n, uint32_t now)
{
    uint8_t type = p[1];
    if (type == T_READY && n >= 6 && !l->started && !l->waiting) {
        copy_name(l->peer, p + 6, n - 6);
        if ((int)rd32(p + 2) < l->len) {
            l->mode = IRLINK_IDLE;
            return IRL_TOO_BIG;
        }
        l->tries = 0;
        send_current(l, now);
        return IRL_PEER;
    }
    if (type == T_BUSY && !l->started) { /* answering a probe or the start */
        if (n > 2) {
            copy_name(l->peer, p + 2, n - 2);
        }
        l->mode = IRLINK_IDLE;
        return IRL_BUSY;
    }
    if (!l->waiting) {
        return IRL_NONE;
    }
    if (type == T_BUSY || type == T_TOOBIG || type == T_NAK) {
        l->mode = IRLINK_IDLE;
        return type == T_BUSY ? IRL_BUSY : type == T_TOOBIG ? IRL_TOO_BIG : IRL_FAILED;
    }
    if (type != T_ACK || n < 3) {
        return IRL_NONE;
    }
    uint8_t want = l->started ? (uint8_t)l->chunk : START_SEQ;
    if (p[2] != want) {
        return IRL_NONE; /* an old ack */
    }
    l->waiting = false;
    l->tries = 0;
    if (!l->started) {
        l->started = true;
        l->chunk = 0;
    } else if (++l->chunk >= chunks(l->len)) {
        l->mode = IRLINK_IDLE;
        return IRL_SENT;
    }
    send_current(l, now);
    return IRL_NONE;
}

static irlink_ev_t receiver_frame(irlink_t *l, const uint8_t *p, int n, uint32_t now)
{
    uint8_t type = p[1];
    l->last_rx = now;
    if (type == T_PROBE) {
        if (l->holding || l->refuse) {
            send_name(l, T_BUSY, NULL, 0); /* named, so the sender can say who */
            return IRL_NONE;
        }
        copy_name(l->peer, p + 2, n - 2);
        uint8_t m[4];
        wr32(m, (uint32_t)l->cap);
        send_name(l, T_READY, m, 4);
        return IRL_NONE;
    }
    if (type == T_START && n >= 10) {
        if (l->holding || l->refuse) {
            send_frame(l, T_BUSY, NULL, 0);
            return IRL_NONE;
        }
        int len = (int)rd32(p + 2);
        if (len < 0 || len > l->cap) {
            send_frame(l, T_TOOBIG, NULL, 0);
            return IRL_NONE;
        }
        l->expect_len = len;
        l->expect_crc = rd32(p + 6);
        l->expect_chunk = 0;
        l->got = 0;
        l->receiving = true;
        send_ack(l, START_SEQ);
        return IRL_NONE;
    }
    if (type == T_DATA && n >= 3 && (l->receiving || l->holding) &&
        p[2] == (uint8_t)(l->expect_chunk - 1)) {
        send_ack(l, p[2]); /* our ack was lost (the last one too): say it again */
        return IRL_NONE;
    }
    if (type == T_DATA && n >= 3 && l->receiving) {
        uint8_t seq = p[2];
        if (seq != (uint8_t)l->expect_chunk) {
            return IRL_NONE;
        }
        int len = n - 3, off = l->expect_chunk * IRLINK_CHUNK;
        int want = l->expect_len - off;
        want = want > IRLINK_CHUNK ? IRLINK_CHUNK : want;
        if (len != want) {
            return IRL_NONE;
        }
        memcpy(l->buf + off, p + 3, (size_t)len);
        l->got = off + len;
        l->expect_chunk++;
        if (l->expect_chunk < chunks(l->expect_len)) {
            send_ack(l, seq);
            return IRL_NONE;
        }
        l->receiving = false;
        if (crc32_update(0, l->buf, l->expect_len) != l->expect_crc) {
            send_frame(l, T_NAK, NULL, 0);
            return IRL_NONE;
        }
        if (l->refuse) {
            /* Another beam's offer opened while this one arrived: never ack what would be
             * dropped; the sender reports "busy" and can try again. */
            send_frame(l, T_BUSY, NULL, 0);
            return IRL_NONE;
        }
        send_ack(l, seq);
        l->holding = true;
        return IRL_RECEIVED;
    }
    return IRL_NONE;
}

static irlink_ev_t frame(irlink_t *l, uint32_t now)
{
    int n = l->rxn;
    if (n < 4 || irlink_fcs(l->rx, n - 2) != (uint16_t)(l->rx[n - 2] | l->rx[n - 1] << 8)) {
        return IRL_NONE; /* damaged */
    }
    n -= 2;
    if (l->rx[0] != IRLINK_VERSION) {
        return IRL_NONE;
    }
    if (l->mode == IRLINK_SEND) {
        return sender_frame(l, l->rx, n, now);
    }
    if (l->mode == IRLINK_LISTEN) {
        return receiver_frame(l, l->rx, n, now);
    }
    return IRL_NONE;
}

irlink_ev_t irlink_feed(irlink_t *l, const uint8_t *data, int n, uint32_t now)
{
    irlink_ev_t ev = IRL_NONE;
    for (int i = 0; i < n; i++) {
        uint8_t b = data[i];
        if (b == BOF) {
            l->in_frame = true;
            l->esc = l->overrun = false;
            l->rxn = 0;
            continue;
        }
        if (!l->in_frame) {
            continue;
        }
        if (b == EOF_) {
            l->in_frame = false;
            if (!l->overrun && !l->esc) {
                irlink_ev_t e = frame(l, now);
                if (e != IRL_NONE) {
                    ev = e;
                }
            }
            continue;
        }
        if (b == CE) {
            l->esc = true;
            continue;
        }
        if (l->esc) {
            b ^= 0x20;
            l->esc = false;
        }
        if (l->rxn < (int)sizeof(l->rx)) {
            l->rx[l->rxn++] = b;
        } else {
            l->overrun = true;
        }
    }
    return ev;
}

irlink_ev_t irlink_tick(irlink_t *l, uint32_t now)
{
    if (l->mode == IRLINK_LISTEN && l->receiving && (int32_t)(now - l->last_rx) >= IRLINK_IDLE_MS) {
        l->receiving = false; /* the sender went away part way */
        return IRL_NONE;
    }
    if (l->mode != IRLINK_SEND || (int32_t)(now - l->due) < 0) {
        return IRL_NONE;
    }
    if (!l->started && !l->waiting) { /* nobody yet: probe again */
        send_name(l, T_PROBE, NULL, 0);
        l->due = now + IRLINK_PROBE_MS;
        return IRL_NONE;
    }
    if (l->tries >= IRLINK_TRIES) {
        l->mode = IRLINK_IDLE;
        return IRL_FAILED;
    }
    send_current(l, now);
    return IRL_NONE;
}

int irlink_due_ms(const irlink_t *l, uint32_t now)
{
    if (l->mode == IRLINK_SEND) {
        int32_t d = (int32_t)(l->due - now);
        return d < 0 ? 0 : (int)d;
    }
    if (l->mode == IRLINK_LISTEN && l->receiving) {
        int32_t d = (int32_t)(l->last_rx + IRLINK_IDLE_MS - now);
        return d < 0 ? 0 : (int)d;
    }
    return -1;
}

const char *irlink_peer(const irlink_t *l)
{
    return l->peer;
}

int irlink_received(const irlink_t *l)
{
    return l->holding ? l->expect_len : 0;
}

const char *irlink_from(const irlink_t *l)
{
    return l->peer;
}

void irlink_release(irlink_t *l)
{
    l->holding = false;
}
