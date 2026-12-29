#include "os/nfc_read.h"

#include <stdio.h>
#include <string.h>

#include "os/ndef.h"

#define T2_TIMEOUT 10  /* ms */
#define FRAME      260 /* largest ISO-DEP frame (FSD 256) plus room */
#define T2_AREA    1024 /* largest Type 2 NDEF area handled (NTAG216: 888 bytes) */

static const uint8_t s_ndef_aid[] = {0xd2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01};

/* ---- Type 2 ---------------------------------------------------------------------------- */

static int t2_cmd(const uint8_t *tx, int n, uint8_t *rx, int cap)
{
    int bits = hal_nfc_transceive(tx, n * 8, rx, cap, HAL_NFC_CRC, T2_TIMEOUT);
    if (bits == 4) {
        return rx[0] == 0x0a ? 0 : HAL_NFC_E_PROTO; /* ACK, or NAK */
    }
    return bits < 0 ? bits : bits / 8;
}

/* The tag again after a NAK (which sends it back to idle). */
static bool reselect(const nfc_tag_t *t)
{
    hal_nfc_target_t again;
    return hal_nfc_poll(t->id.tech, &again) == 1 && again.uid_len == t->id.uid_len &&
           !memcmp(again.uid, t->id.uid, again.uid_len);
}

static int t2_read(nfc_tag_t *t)
{
    uint8_t rx[32];
    t->kind = NFC_K_T2;
    t->unit = 4;
    uint8_t v[1] = {0x60};
    int pages = 0;
    if (t2_cmd(v, 1, rx, sizeof(rx)) == 8) {
        memcpy(t->version, rx, 8);
        t->has_version = true;
        pages = nfc_t2_pages(t->version, t->model, sizeof(t->model));
    } else {
        snprintf(t->model, sizeof(t->model), "Ultralight");
        if (!reselect(t)) {
            return NFC_E_LOST;
        }
    }
    int max = pages ? pages : NFC_MEM_MAX / 4;
    int got = 0;
    for (int p = 0; p < max; p += 4) {
        uint8_t cmd[2] = {0x30, (uint8_t)p};
        int n = t2_cmd(cmd, 2, rx, sizeof(rx));
        if (n == 16) {
            int k = max - p < 4 ? max - p : 4;
            memcpy(t->mem + p * 4, rx, (size_t)k * 4);
            for (int i = 0; i < k; i++) {
                nfc_tag_set_known(t, p + i, true);
            }
            got = p + k;
            continue;
        }
        if (!pages && n != HAL_NFC_E_TIMEOUT) {
            break; /* past the end of a tag of unknown size */
        }
        t->partial = true; /* protected pages (a password), or the tag left */
        if (!reselect(t)) {
            break;
        }
    }
    t->units = (uint16_t)(pages ? pages : got);
    t->size = (uint32_t)t->units * 4;
    if (t->has_version) {
        uint8_t sig[2] = {0x3c, 0x00};
        if (t2_cmd(sig, 2, rx, sizeof(rx)) == 32) {
            memcpy(t->sig, rx, 32);
            t->has_sig = true;
        }
    }
    if (got == 0) {
        return NFC_E_LOST;
    }
    return 1;
}

/* Page 3 (the capability container): the NDEF area's size in bytes, 0 if not set up. */
static uint32_t t2_area(const uint8_t cc[4])
{
    return cc[0] == 0xe1 ? (uint32_t)cc[2] * 8 : 0;
}

static int t2_write_pages(int first, const uint8_t *data, int pages)
{
    for (int i = 0; i < pages; i++) {
        uint8_t cmd[6] = {0xa2, (uint8_t)(first + i)};
        memcpy(cmd + 2, data + i * 4, 4);
        uint8_t rx[4];
        int rc = t2_cmd(cmd, 6, rx, sizeof(rx));
        if (rc < 0) {
            return rc == HAL_NFC_E_PROTO ? NFC_E_LOCKED : NFC_E_LOST;
        }
    }
    return 1;
}

static int t2_write_ndef(const uint8_t *msg, uint32_t len)
{
    uint8_t rx[32];
    uint8_t cmd[2] = {0x30, 3};
    if (t2_cmd(cmd, 2, rx, sizeof(rx)) != 16) {
        return NFC_E_LOST;
    }
    uint32_t area = t2_area(rx);
    if (!area) {
        return NFC_E_TYPE; /* not formatted for NDEF */
    }
    if ((rx[3] & 0xf0) != 0) {
        return NFC_E_LOCKED;
    }
    uint8_t buf[T2_AREA];
    int n = ndef_t2_wrap(msg, len, buf, sizeof(buf));
    if (n < 0 || (uint32_t)n > area) {
        return NFC_E_FULL;
    }
    int pages = (n + 3) / 4;
    memset(buf + n, 0, (size_t)(pages * 4 - n));
    return t2_write_pages(4, buf, pages);
}

/* ---- ISO-DEP (Type 4 and smart cards) -------------------------------------------------- */

typedef struct {
    uint8_t bn;
    int timeout;
} isodep_t;

/* Sends one command APDU; the answer (data + status) goes to out. Its length, or < 0. */
static int isodep(isodep_t *d, const uint8_t *apdu, int n, uint8_t *out, int cap)
{
    uint8_t tx[FRAME], rx[FRAME];
    if (n + 1 > (int)sizeof(tx)) {
        return HAL_NFC_E_PROTO;
    }
    tx[0] = (uint8_t)(0x02 | d->bn);
    memcpy(tx + 1, apdu, (size_t)n);
    int bits = hal_nfc_transceive(tx, (n + 1) * 8, rx, sizeof(rx), HAL_NFC_CRC, d->timeout);
    int got = 0;
    for (int guard = 0; guard < 64; guard++) {
        if (bits < 8) {
            return bits < 0 ? bits : HAL_NFC_E_PROTO;
        }
        int k = bits / 8;
        uint8_t pcb = rx[0];
        if ((pcb & 0xf7) == 0xf2 && k >= 2) { /* waiting time extension: grant it */
            uint8_t wtx[2] = {pcb, rx[1]};
            bits = hal_nfc_transceive(wtx, 16, rx, sizeof(rx), HAL_NFC_CRC, d->timeout * (rx[1] & 0x3f));
            continue;
        }
        if ((pcb & 0xe2) != 0x02) {
            return HAL_NFC_E_PROTO;
        }
        d->bn ^= 1;
        if (got + k - 1 > cap) {
            return HAL_NFC_E_PROTO;
        }
        memcpy(out + got, rx + 1, (size_t)(k - 1));
        got += k - 1;
        if (!(pcb & 0x10)) {
            return got;
        }
        uint8_t ack[1] = {(uint8_t)(0xa2 | d->bn)}; /* more: ask for it */
        bits = hal_nfc_transceive(ack, 8, rx, sizeof(rx), HAL_NFC_CRC, d->timeout);
    }
    return HAL_NFC_E_PROTO;
}

static uint16_t sw_of(const uint8_t *r, int n)
{
    return n >= 2 ? (uint16_t)(r[n - 2] << 8 | r[n - 1]) : 0;
}

static bool select_aid(isodep_t *d, const uint8_t *aid, int len)
{
    uint8_t c[32] = {0x00, 0xa4, 0x04, 0x00, (uint8_t)len};
    memcpy(c + 5, aid, (size_t)len);
    c[5 + len] = 0x00;
    uint8_t r[258];
    int n = isodep(d, c, 6 + len, r, sizeof(r));
    return n >= 2 && sw_of(r, n) == 0x9000;
}

static bool select_file(isodep_t *d, uint16_t id)
{
    uint8_t c[7] = {0x00, 0xa4, 0x00, 0x0c, 0x02, (uint8_t)(id >> 8), (uint8_t)id};
    uint8_t r[8];
    int n = isodep(d, c, 7, r, sizeof(r));
    return n >= 2 && sw_of(r, n) == 0x9000;
}

/* READ BINARY: k bytes at off into out. Bytes read, or < 0. */
static int read_bin(isodep_t *d, uint32_t off, int k, uint8_t *out)
{
    uint8_t c[5] = {0x00, 0xb0, (uint8_t)(off >> 8), (uint8_t)off, (uint8_t)k};
    uint8_t r[260];
    int n = isodep(d, c, 5, r, sizeof(r));
    if (n < 2 || sw_of(r, n) != 0x9000) {
        return n < 0 ? n : HAL_NFC_E_PROTO;
    }
    memcpy(out, r, (size_t)(n - 2));
    return n - 2;
}

static int update_bin(isodep_t *d, uint32_t off, const uint8_t *data, int k)
{
    uint8_t c[5 + 255] = {0x00, 0xd6, (uint8_t)(off >> 8), (uint8_t)off, (uint8_t)k};
    memcpy(c + 5, data, (size_t)k);
    uint8_t r[8];
    int n = isodep(d, c, 5 + k, r, sizeof(r));
    if (n < 2) {
        return n < 0 ? n : HAL_NFC_E_PROTO;
    }
    uint16_t s = sw_of(r, n);
    return s == 0x9000 ? k : (s == 0x6982 ? NFC_E_LOCKED : HAL_NFC_E_PROTO);
}

typedef struct {
    uint16_t mle, mlc, file;
    uint32_t max;
    bool writable;
} t4cc_t;

/* RATS; the ATS goes to the tag (if given). */
static int rats(isodep_t *d, nfc_tag_t *t)
{
    uint8_t cmd[2] = {0xe0, 0x80}; /* FSD 256, CID 0 */
    uint8_t ats[64];
    int bits = hal_nfc_transceive(cmd, 16, ats, sizeof(ats), HAL_NFC_CRC, 20);
    if (bits < 8) {
        return bits < 0 ? bits : HAL_NFC_E_PROTO;
    }
    int n = bits / 8;
    if (t) {
        t->ats_len = (uint8_t)(n < (int)sizeof(t->ats) ? n : (int)sizeof(t->ats));
        memcpy(t->ats, ats, t->ats_len);
    }
    /* Frame waiting time from the FWI in TB (if present): 302 us << FWI. */
    int fwi = 4;
    if (n >= 2 && (ats[1] & 0x20)) {
        int at = 2 + ((ats[1] & 0x10) ? 1 : 0);
        if (at < n) {
            fwi = ats[at] >> 4;
        }
    }
    d->timeout = (int)((302u << (fwi > 14 ? 14 : fwi)) / 1000u) + 10;
    d->bn = 0;
    return 0;
}

static void deselect(void)
{
    uint8_t c[1] = {0xc2}, r[4];
    hal_nfc_transceive(c, 8, r, sizeof(r), HAL_NFC_CRC, 20);
}

static bool read_cc(isodep_t *d, t4cc_t *cc)
{
    uint8_t b[15];
    if (!select_file(d, 0xe103) || read_bin(d, 0, 15, b) != 15 || b[7] != 0x04) {
        return false;
    }
    cc->mle = (uint16_t)(b[3] << 8 | b[4]);
    cc->mlc = (uint16_t)(b[5] << 8 | b[6]);
    cc->file = (uint16_t)(b[9] << 8 | b[10]);
    cc->max = (uint32_t)(b[11] << 8 | b[12]);
    cc->writable = b[14] == 0x00;
    if (cc->mle < 15 || cc->mle > 0xf0) {
        cc->mle = cc->mle < 15 ? 15 : 0xf0;
    }
    if (cc->mlc == 0 || cc->mlc > 0xf0) {
        cc->mlc = 0xf0;
    }
    return true;
}

static int t4_read(nfc_tag_t *t)
{
    isodep_t d;
    int rc = rats(&d, t);
    if (rc < 0) {
        return NFC_E_LOST;
    }
    t4cc_t cc;
    if (select_aid(&d, s_ndef_aid, sizeof(s_ndef_aid)) && read_cc(&d, &cc) && select_file(&d, cc.file)) {
        t->kind = NFC_K_T4;
        t->unit = 1;
        snprintf(t->model, sizeof(t->model), "Type 4 tag");
        uint8_t nl[2];
        if (read_bin(&d, 0, 2, nl) != 2) {
            return NFC_E_LOST;
        }
        uint32_t len = (uint32_t)(nl[0] << 8 | nl[1]);
        uint32_t want = len + 2;
        t->size = cc.max > NFC_MEM_MAX ? NFC_MEM_MAX : cc.max;
        if (want > t->size) {
            want = t->size;
            t->partial = true;
        }
        memcpy(t->mem, nl, 2);
        for (uint32_t off = 2; off < want;) {
            int k = (int)(want - off < cc.mle ? want - off : cc.mle);
            int got = read_bin(&d, off, k, t->mem + off);
            if (got <= 0) {
                t->partial = true;
                return NFC_E_LOST;
            }
            off += (uint32_t)got;
        }
        deselect();
        return 1;
    }
    /* No NDEF: a card that keeps its data to itself. Say what it is, read nothing else. */
    t->kind = NFC_K_SECURE;
    static const uint8_t ppse[] = "2PAY.SYS.DDF01";
    uint8_t r[16];
    uint8_t gv[5] = {0x90, 0x60, 0x00, 0x00, 0x00};
    if (select_aid(&d, ppse, (int)sizeof(ppse) - 1)) {
        snprintf(t->model, sizeof(t->model), "Payment card");
    } else if (isodep(&d, gv, 5, r, sizeof(r)) >= 2 && r[0] != 0x6d) {
        snprintf(t->model, sizeof(t->model), "DESFire");
    } else {
        snprintf(t->model, sizeof(t->model), "Smart card");
    }
    deselect();
    return 1;
}

static int t4_write_ndef(const uint8_t *msg, uint32_t len)
{
    isodep_t d;
    if (rats(&d, NULL) < 0) {
        return NFC_E_LOST;
    }
    t4cc_t cc;
    if (!select_aid(&d, s_ndef_aid, sizeof(s_ndef_aid)) || !read_cc(&d, &cc)) {
        return NFC_E_TYPE;
    }
    if (!cc.writable) {
        return NFC_E_LOCKED;
    }
    if (len + 2 > cc.max) {
        return NFC_E_FULL;
    }
    if (!select_file(&d, cc.file)) {
        return NFC_E_LOST;
    }
    uint8_t zero[2] = {0, 0};
    int rc = update_bin(&d, 0, zero, 2); /* empty while writing, as the spec asks */
    for (uint32_t off = 0; rc >= 0 && off < len;) {
        int k = (int)(len - off < cc.mlc ? len - off : cc.mlc);
        rc = update_bin(&d, off + 2, msg + off, k);
        off += (uint32_t)k;
    }
    uint8_t nl[2] = {(uint8_t)(len >> 8), (uint8_t)len};
    if (rc >= 0) {
        rc = update_bin(&d, 0, nl, 2);
    }
    deselect();
    return rc < 0 ? (rc == NFC_E_LOCKED ? rc : NFC_E_LOST) : 1;
}

/* ---- Finding a tag --------------------------------------------------------------------- */

static bool classic_sak(uint8_t sak)
{
    return sak == 0x08 || sak == 0x18 || sak == 0x09 || sak == 0x88 || sak == 0x01;
}

int nfc_read(nfc_tag_t *t)
{
    nfc_tag_clear(t);
    int rc = hal_nfc_poll(HAL_NFC_A | HAL_NFC_F | HAL_NFC_V, &t->id);
    if (rc <= 0) {
        return rc == 0 ? NFC_E_NONE : rc;
    }
    switch (t->id.tech) {
    case HAL_NFC_A:
        if (t->id.sak & 0x20) {
            return t4_read(t);
        }
        if (classic_sak(t->id.sak)) {
            t->kind = NFC_K_CLASSIC;
            t->unit = 16;
            t->partial = true; /* sectors need keys: read later with mifare_read() */
            t->units = t->id.sak == 0x18 ? 256 : t->id.sak == 0x09 ? 20 : 64; /* 4K / Mini / 1K */
            t->size = (uint32_t)t->units * 16;
            snprintf(t->model, sizeof(t->model), "%s",
                     t->id.sak == 0x18 ? "MIFARE Classic 4K"
                     : t->id.sak == 0x09 ? "MIFARE Classic Mini"
                                         : "MIFARE Classic 1K");
            return 1;
        }
        return t2_read(t);
    case HAL_NFC_F:
        t->kind = NFC_K_F;
        snprintf(t->model, sizeof(t->model), "FeliCa");
        return 1;
    case HAL_NFC_V:
        t->kind = NFC_K_V;
        snprintf(t->model, sizeof(t->model), "ISO 15693 tag");
        return 1;
    default:
        t->kind = NFC_K_UNKNOWN;
        snprintf(t->model, sizeof(t->model), "Unknown tag");
        return 1;
    }
}

/* The tag in the field, found but not read: 1, NFC_E_NONE or an error. */
static int find(hal_nfc_target_t *id)
{
    int rc = hal_nfc_poll(HAL_NFC_A, id);
    return rc <= 0 ? (rc == 0 ? NFC_E_NONE : rc) : 1;
}

int nfc_write_ndef(const uint8_t *msg, uint32_t len)
{
    hal_nfc_target_t id;
    int rc = find(&id);
    if (rc <= 0) {
        return rc;
    }
    if (id.sak & 0x20) {
        return t4_write_ndef(msg, len);
    }
    if (classic_sak(id.sak)) {
        return NFC_E_TYPE;
    }
    return t2_write_ndef(msg, len);
}

int nfc_write_copy(const nfc_tag_t *src)
{
    hal_nfc_target_t id;
    int rc = find(&id);
    if (rc <= 0) {
        return rc;
    }
    if (src->kind == NFC_K_T2 && !(id.sak & 0x20) && !classic_sak(id.sak)) {
        /* Page by page: the source's NDEF area (from its capability container). */
        uint8_t rx[32];
        uint8_t cmd[2] = {0x30, 3};
        if (t2_cmd(cmd, 2, rx, sizeof(rx)) != 16) {
            return NFC_E_LOST;
        }
        uint32_t src_area = t2_area(src->mem + 12), dst_area = t2_area(rx);
        if (!src_area) {
            src_area = src->size > 16 ? src->size - 16 : 0;
        }
        if (dst_area && src_area > dst_area) {
            return NFC_E_FULL;
        }
        if (!dst_area && src->mem[12] == 0xe1) {
            rc = t2_write_pages(3, src->mem + 12, 1); /* format it like the source */
            if (rc < 0) {
                return rc;
            }
        }
        int pages = (int)((src_area + 3) / 4);
        if (4 + pages > src->units) {
            pages = src->units - 4;
        }
        return pages > 0 ? t2_write_pages(4, src->mem + 16, pages) : NFC_E_TYPE;
    }
    const uint8_t *msg;
    uint32_t len;
    if (!nfc_tag_ndef(src, &msg, &len)) {
        return NFC_E_TYPE;
    }
    if (id.sak & 0x20) {
        return t4_write_ndef(msg, len);
    }
    if (classic_sak(id.sak)) {
        return NFC_E_TYPE;
    }
    return t2_write_ndef(msg, len);
}

const char *nfc_error_text(int rc)
{
    switch (rc) {
    case NFC_E_NONE:
        return "No tag was found.";
    case NFC_E_LOST:
    case HAL_NFC_E_TIMEOUT:
    case HAL_NFC_E_CRC:
        return "The tag moved away. Hold it still and try again.";
    case NFC_E_TYPE:
        return "This kind of tag cannot be written this way.";
    case NFC_E_FULL:
        return "The data does not fit on this tag.";
    case NFC_E_LOCKED:
        return "The tag is read-only.";
    case HAL_NFC_E_NOCHIP:
        return "This device doesn't have NFC.";
    default:
        return "The tag did not answer as expected.";
    }
}
