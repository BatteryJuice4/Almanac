#include "os/nfc_emu.h"

#include <stdio.h>
#include <string.h>

/* Type 2 commands */
#define T2_READ      0x30
#define T2_FAST_READ 0x3a
#define T2_WRITE     0xa2
#define T2_VERSION   0x60
#define T2_READ_SIG  0x3c
#define T2_HALT      0x50
#define T2_ACK       0x0a
#define T2_NAK       0x00

/* ISO-DEP */
#define RATS        0xe0
#define PCB_I       0x02
#define PCB_CHAIN   0x10
#define PCB_CID     0x08
#define PCB_NAD     0x04
#define PCB_R       0xa2
#define PCB_R_NAK   0x10
#define PCB_DESEL   0xc2
#define FILE_CC     1
#define FILE_NDEF   2
#define MLE         0xf0 /* largest READ BINARY answer (fits a 256-byte frame) */

static const uint8_t s_ndef_aid[] = {0xd2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01};
static const uint8_t s_def_ats[] = {0x05, 0x78, 0x80, 0x80, 0x00}; /* FSC 256, FWI 8 */

void nfc_emu_init(nfc_emu_t *e, nfc_tag_t *tag, bool read_only)
{
    memset(e, 0, sizeof(*e));
    e->tag = tag;
    e->read_only = read_only;
}

void nfc_emu_target(const nfc_tag_t *tag, hal_nfc_target_t *out)
{
    *out = tag->id;
    out->tech = HAL_NFC_A;
    if (tag->kind == NFC_K_T4) {
        out->sak |= 0x20; /* ISO-DEP */
    }
    if (out->uid_len != 4 && out->uid_len != 7) {
        /* The reader chip acts as a tag with a 4- or 7-byte UID only (a 10-byte, triple
         * size one included): a 7-byte random ID, and the ATQA saying so. */
        out->uid_len = 7;
        memset(out->uid, 0, sizeof(out->uid));
        out->uid[0] = 0x08; /* "random ID" range */
        /* ATQA's UID size bits: double. */
        out->atqa[0] = (uint8_t)((out->atqa[0] & 0x3F) | 0x40);
    }
}

static int bytes(int n)
{
    return n * 8;
}

/* A 4-bit ACK or NAK, sent without CRC. */
static int ack(uint8_t *tx, unsigned *flags, uint8_t v)
{
    tx[0] = v;
    *flags = 0;
    return 4;
}

/* ---- Type 2 ---------------------------------------------------------------------------- */

static int t2(nfc_emu_t *e, const uint8_t *rx, int n, uint8_t *tx, int cap, unsigned *flags)
{
    nfc_tag_t *t = e->tag;
    int pages = t->units;
    switch (rx[0]) {
    case T2_READ:
        if (n < 2 || rx[1] >= pages || cap < 16) {
            return ack(tx, flags, T2_NAK);
        }
        for (int i = 0; i < 16; i++) {
            tx[i] = t->mem[((rx[1] * 4) + i) % (pages * 4)]; /* rolls over to page 0 */
        }
        *flags = HAL_NFC_CRC;
        return bytes(16);
    case T2_FAST_READ: {
        if (n < 3 || rx[1] > rx[2] || rx[2] >= pages || (rx[2] - rx[1] + 1) * 4 > cap) {
            return ack(tx, flags, T2_NAK);
        }
        int k = (rx[2] - rx[1] + 1) * 4;
        memcpy(tx, t->mem + rx[1] * 4, (size_t)k);
        *flags = HAL_NFC_CRC;
        return bytes(k);
    }
    case T2_WRITE: {
        int p = n >= 6 ? rx[1] : -1;
        if (p < 2 || p >= pages || e->read_only) {
            return ack(tx, flags, T2_NAK);
        }
        if (p == 2) { /* lock bytes only gain bits; the ID bytes stay */
            t->mem[10] |= rx[4];
            t->mem[11] |= rx[5];
        } else if (p == 3) { /* one-time bits */
            for (int i = 0; i < 4; i++) {
                t->mem[12 + i] |= rx[2 + i];
            }
        } else {
            memcpy(t->mem + p * 4, rx + 2, 4);
        }
        e->written = true;
        return ack(tx, flags, T2_ACK);
    }
    case T2_VERSION:
        if (!t->has_version) {
            return ack(tx, flags, T2_NAK);
        }
        memcpy(tx, t->version, 8);
        *flags = HAL_NFC_CRC;
        return bytes(8);
    case T2_READ_SIG:
        if (!t->has_sig || cap < 32) {
            return ack(tx, flags, T2_NAK);
        }
        memcpy(tx, t->sig, 32);
        *flags = HAL_NFC_CRC;
        return bytes(32);
    case T2_HALT:
        return -1;
    default:
        return ack(tx, flags, T2_NAK);
    }
}

/* ---- Type 4 ---------------------------------------------------------------------------- */

static int sw(uint8_t *out, int at, uint16_t v)
{
    out[at] = (uint8_t)(v >> 8);
    out[at + 1] = (uint8_t)v;
    return at + 2;
}

static void cc_file(const nfc_emu_t *e, uint8_t cc[15])
{
    uint32_t size = e->tag->size > 0xfffe ? 0xfffe : e->tag->size;
    const uint8_t c[15] = {0x00, 0x0f, 0x20, 0x00, MLE, 0x00, MLE, 0x04, 0x06, 0xe1, 0x04,
                           (uint8_t)(size >> 8), (uint8_t)size, 0x00,
                           e->read_only ? 0xff : 0x00};
    memcpy(cc, c, 15);
}

/* One command APDU; the answer goes to out (data + status). */
static int apdu(nfc_emu_t *e, const uint8_t *c, int n, uint8_t *out, int cap)
{
    if (n < 4) {
        return sw(out, 0, 0x6700);
    }
    if (c[0] != 0x00) {
        return sw(out, 0, 0x6e00);
    }
    int lc = n > 5 ? c[4] : 0;
    const uint8_t *data = c + 5;
    if (n > 4 && 5 + lc > n) {
        return sw(out, 0, 0x6700);
    }
    switch (c[1]) {
    case 0xa4: /* SELECT */
        if (c[2] == 0x04 && lc == (int)sizeof(s_ndef_aid) && !memcmp(data, s_ndef_aid, (size_t)lc)) {
            e->app = true;
            e->file = 0;
            return sw(out, 0, 0x9000);
        }
        if (c[2] == 0x00 && lc == 2 && e->app) {
            uint16_t id = (uint16_t)(data[0] << 8 | data[1]);
            if (id == 0xe103 || id == 0xe104) {
                e->file = id == 0xe103 ? FILE_CC : FILE_NDEF;
                return sw(out, 0, 0x9000);
            }
        }
        return sw(out, 0, 0x6a82);
    case 0xb0: { /* READ BINARY */
        uint32_t off = (uint32_t)c[2] << 8 | c[3];
        int le = n == 5 ? (c[4] ? c[4] : 256) : 256;
        uint8_t cc[15];
        const uint8_t *f;
        uint32_t flen;
        if (e->file == FILE_CC) {
            cc_file(e, cc);
            f = cc;
            flen = sizeof(cc);
        } else if (e->file == FILE_NDEF) {
            f = e->tag->mem;
            flen = e->tag->size;
        } else {
            return sw(out, 0, 0x6986);
        }
        if (off > flen) {
            return sw(out, 0, 0x6b00);
        }
        uint32_t k = flen - off;
        if (k > (uint32_t)le) {
            k = (uint32_t)le;
        }
        if (k > MLE || (int)k + 2 > cap) {
            k = (uint32_t)(cap - 2 < MLE ? cap - 2 : MLE);
        }
        memcpy(out, f + off, k);
        return sw(out, (int)k, 0x9000);
    }
    case 0xd6: { /* UPDATE BINARY */
        uint32_t off = (uint32_t)c[2] << 8 | c[3];
        if (e->file != FILE_NDEF || e->read_only) {
            return sw(out, 0, 0x6982);
        }
        if (off + (uint32_t)lc > e->tag->size) {
            return sw(out, 0, 0x6b00);
        }
        memcpy(e->tag->mem + off, data, (size_t)lc);
        e->written = true;
        return sw(out, 0, 0x9000);
    }
    default:
        return sw(out, 0, 0x6d00);
    }
}

static int t4(nfc_emu_t *e, const uint8_t *rx, int n, uint8_t *tx, int cap, unsigned *flags)
{
    *flags = HAL_NFC_CRC;
    if (!e->active) {
        if (rx[0] != RATS) {
            return 0;
        }
        const nfc_tag_t *t = e->tag;
        int k = t->ats_len ? t->ats_len : (int)sizeof(s_def_ats);
        memcpy(tx, t->ats_len ? t->ats : s_def_ats, (size_t)k);
        e->active = true;
        e->cmd_len = 0;
        return bytes(k);
    }
    uint8_t pcb = rx[0];
    if ((pcb & 0xc0) == 0xc0) { /* S-block */
        if ((pcb & 0xf7) == PCB_DESEL) {
            tx[0] = rx[0];
            e->active = false;
            e->app = false;
            e->file = 0;
            return bytes(1);
        }
        return 0;
    }
    if ((pcb & 0xe6) == 0xa2) { /* R-block: NAK asks for the last answer again */
        if ((pcb & PCB_R_NAK) && e->last_len > 0 && e->last_len <= cap) {
            memcpy(tx, e->last, (size_t)e->last_len);
            return bytes(e->last_len);
        }
        return 0;
    }
    if ((pcb & 0xe2) != PCB_I) {
        return 0;
    }
    int h = 1 + ((pcb & PCB_CID) ? 1 : 0) + ((pcb & PCB_NAD) ? 1 : 0);
    if (n < h) {
        return 0;
    }
    if (e->cmd_len + (n - h) > (int)sizeof(e->cmd)) {
        e->cmd_len = 0;
        return 0;
    }
    memcpy(e->cmd + e->cmd_len, rx + h, (size_t)(n - h));
    e->cmd_len += n - h;
    int o = 0;
    tx[o++] = (uint8_t)(PCB_I | (pcb & 1)); /* same block number */
    if (pcb & PCB_CID) {
        tx[0] |= PCB_CID;
        tx[o++] = rx[1];
    }
    if (pcb & PCB_CHAIN) { /* more to come: acknowledge this part */
        tx[0] = (uint8_t)(PCB_R | (pcb & 1) | (pcb & PCB_CID));
        return bytes(o);
    }
    o += apdu(e, e->cmd, e->cmd_len, tx + o, cap - o);
    e->cmd_len = 0;
    if (o <= (int)sizeof(e->last)) {
        memcpy(e->last, tx, (size_t)o);
        e->last_len = o;
    }
    return bytes(o);
}

int nfc_emu_respond(void *ctx, const uint8_t *rx, int rx_bits, uint8_t *tx, int tx_cap,
                    unsigned *flags)
{
    nfc_emu_t *e = ctx;
    int n = rx_bits / 8;
    if (!e || !e->tag) {
        return 0;
    }
    if (rx_bits == 0) { /* a new selection: start over */
        e->active = false;
        e->app = false;
        e->file = 0;
        e->cmd_len = 0;
        e->last_len = 0;
        return 0;
    }
    if (n < 1) {
        return 0;
    }
    e->selected = true;
    switch (e->tag->kind) {
    case NFC_K_T2:
        return t2(e, rx, n, tx, tx_cap, flags);
    case NFC_K_T4:
        return t4(e, rx, n, tx, tx_cap, flags);
    default:
        return 0;
    }
}

bool nfc_emu_make_t4(nfc_tag_t *t, const uint8_t *msg, uint32_t len)
{
    if (len + 2 > NFC_MEM_MAX) {
        return false;
    }
    nfc_tag_clear(t);
    t->kind = NFC_K_T4;
    snprintf(t->model, sizeof(t->model), "Type 4 tag");
    t->id.tech = HAL_NFC_A;
    t->id.atqa[0] = 0x04;
    t->id.sak = 0x20;
    t->unit = 1;
    t->size = len + 2 < 2048 ? 2048 : len + 2; /* room to write back, like a real tag */
    if (t->size > NFC_MEM_MAX) {
        t->size = NFC_MEM_MAX;
    }
    t->units = 0;
    t->mem[0] = (uint8_t)(len >> 8);
    t->mem[1] = (uint8_t)len;
    memcpy(t->mem + 2, msg, len);
    return true;
}
