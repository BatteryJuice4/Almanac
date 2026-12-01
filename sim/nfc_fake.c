#include "nfc_fake.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "os/ndef.h"
#include "os/mifare.h"
#include "os/nfc_emu.h"
#include "os/nfc_read.h"

static nfc_tag_t s_tag;
static nfc_emu_t s_emu;
static bool s_present;

static hal_nfc_target_t s_as;
static hal_nfc_responder_t s_fn;
static void *s_ctx;
static bool s_loop; /* a phone is reading the device: frames go to the device's responder */
static bool s_wake;
static bool s_off;

/* A MIFARE Classic card the reader authenticates to with keys (sim/os/mifare.h). The
 * card image is hidden here; a reader only recovers blocks whose key it supplies. */
static uint8_t s_card[1024];
static crypto1_t s_mc;
static int s_mc_phase;    /* 0 await AUTH, 1 await {nR}{aR}, 2 authenticated */
static uint8_t s_mc_nt[4];

/* ---- Test tags ------------------------------------------------------------------------- */

static void t2_layout(nfc_tag_t *t, int pages, uint8_t cc_size, uint8_t ver_size, const char *model)
{
    static const uint8_t uid[7] = {0x04, 0xa1, 0xb2, 0xc3, 0xd4, 0xe5, 0xf6};
    t->kind = NFC_K_T2;
    snprintf(t->model, sizeof(t->model), "%s", model);
    t->id.tech = HAL_NFC_A;
    t->id.uid_len = 7;
    memcpy(t->id.uid, uid, 7);
    t->id.atqa[0] = 0x44;
    t->id.sak = 0x00;
    t->unit = 4;
    t->units = (uint16_t)pages;
    t->size = (uint32_t)pages * 4;
    uint8_t *m = t->mem;
    m[0] = uid[0];
    m[1] = uid[1];
    m[2] = uid[2];
    m[3] = (uint8_t)(0x88 ^ uid[0] ^ uid[1] ^ uid[2]);
    memcpy(m + 4, uid + 3, 4);
    m[8] = (uint8_t)(uid[3] ^ uid[4] ^ uid[5] ^ uid[6]);
    m[9] = 0x48;
    m[12] = 0xe1;
    m[13] = 0x10;
    m[14] = cc_size;
    m[15] = 0x00;
    m[16] = 0x03; /* an empty NDEF message, as tags come */
    m[17] = 0x00;
    m[18] = 0xfe;
    m[(pages - 3) * 4 + 3] = 0xff; /* AUTH0: no password protection */
    const uint8_t v[8] = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, ver_size, 0x03};
    memcpy(t->version, v, 8);
    t->has_version = true;
    for (int i = 0; i < 32; i++) {
        t->sig[i] = (uint8_t)(0x5a ^ i);
    }
    t->has_sig = true;
    memset(t->known, 0xff, sizeof(t->known));
}

bool nfc_fake_make(nfc_tag_t *t, const char *model, const uint8_t *msg, uint32_t len)
{
    nfc_tag_clear(t);
    if (!strcmp(model, "ntag213")) {
        t2_layout(t, 45, 0x12, 0x0f, "NTAG213");
    } else if (!strcmp(model, "ntag215")) {
        t2_layout(t, 135, 0x3e, 0x11, "NTAG215");
    } else if (!strcmp(model, "ntag216")) {
        t2_layout(t, 231, 0x6d, 0x13, "NTAG216");
    } else if (!strcmp(model, "t4")) {
        nfc_emu_make_t4(t, msg ? msg : (const uint8_t *)"", msg ? len : 0);
        static const uint8_t uid[7] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
        t->id.uid_len = 7;
        memcpy(t->id.uid, uid, 7);
        memset(t->known, 0xff, sizeof(t->known));
        return true;
    } else if (!strcmp(model, "payment")) {
        t->kind = NFC_K_SECURE;
        snprintf(t->model, sizeof(t->model), "Payment card");
        t->id = (hal_nfc_target_t){.tech = HAL_NFC_A, .uid_len = 4, .uid = {0x08, 0x9a, 0x2b, 0x3c},
                                   .atqa = {0x04, 0x00}, .sak = 0x20};
        return true;
    } else if (!strcmp(model, "classic1k")) {
        t->kind = NFC_K_CLASSIC;
        snprintf(t->model, sizeof(t->model), "MIFARE Classic 1K");
        t->id = (hal_nfc_target_t){.tech = HAL_NFC_A, .uid_len = 4, .uid = {0xde, 0xad, 0xbe, 0xef},
                                   .atqa = {0x04, 0x00}, .sak = 0x08};
        t->unit = 16;
        t->units = 64; /* 16 sectors x 4 blocks */
        t->size = 1024;
        /* The hidden card image the emulator answers from (nfc_fake has it; a reader only
         * sees it with the right keys). Block 0: UID + BCC + maker bytes. Each sector's
         * trailer (block 3, 7, ...): key A, access bits, key B. Most sectors use the
         * default key FFFFFFFFFFFF; sector 5 uses a key the reader will not have. */
        memset(s_card, 0, sizeof(s_card));
        memcpy(s_card, t->id.uid, 4);
        s_card[4] = (uint8_t)(t->id.uid[0] ^ t->id.uid[1] ^ t->id.uid[2] ^ t->id.uid[3]);
        s_card[5] = 0x08; /* SAK */
        for (int b = 16; b < 1024; b++) {
            s_card[b] = (uint8_t)(b & 0xff); /* some data to read back */
        }
        for (int sec = 0; sec < 16; sec++) {
            uint8_t *tr = s_card + (sec * 4 + 3) * 16;
            static const uint8_t ff[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
            static const uint8_t secret[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
            memcpy(tr, sec == 5 ? secret : ff, 6); /* key A */
            tr[6] = 0xff;
            tr[7] = 0x07;
            tr[8] = 0x80;
            tr[9] = 0x69;                              /* default access bits */
            memcpy(tr + 10, sec == 5 ? secret : ff, 6); /* key B */
        }
        return true;
    } else if (!strcmp(model, "felica")) {
        t->kind = NFC_K_F;
        snprintf(t->model, sizeof(t->model), "FeliCa");
        t->id = (hal_nfc_target_t){.tech = HAL_NFC_F, .uid_len = 8,
                                   .uid = {0x01, 0x2e, 0x4c, 0x01, 0x02, 0x03, 0x04, 0x05}};
        return true;
    } else {
        return false;
    }
    if (msg && len) {
        int n = ndef_t2_wrap(msg, len, t->mem + 16, t->size - 16);
        if (n < 0) {
            return false;
        }
    }
    return true;
}

/* A bank card as far as a reader that only asks what it is can tell: answers RATS, says
 * yes to selecting the payment directory, no to everything else. */
/* ISO 14443-A CRC, as the reader uses. */
static uint16_t fake_crc_a(const uint8_t *d, int n)
{
    uint16_t crc = 0x6363;
    for (int i = 0; i < n; i++) {
        uint8_t b = d[i] ^ (uint8_t)(crc & 0xff);
        b ^= (uint8_t)(b << 4);
        crc = (uint16_t)((crc >> 8) ^ ((uint16_t)b << 8) ^ ((uint16_t)b << 3) ^ (b >> 4));
    }
    return crc;
}

static int sec_of(int block)
{
    return block / 4; /* 1K card */
}

/* The emulated Classic card: AUTH (cleartext), the {nR}{aR}/{aT} handshake, then
 * enciphered READ. The reader (os/mifare.c) only gets a sector's blocks if it supplies
 * that sector's key; the card checks by running the same cipher with its own key. */
static int classic_respond(const uint8_t *rx, int n_bytes, int rx_bits, uint8_t *tx, unsigned *flags)
{
    if (s_mc_phase == 0 && n_bytes == 2 && (rx[0] == 0x60 || rx[0] == 0x61)) {
        int sec = sec_of(rx[1]);
        const uint8_t *tr = s_card + (sec * 4 + 3) * 16;
        const uint8_t *key = rx[0] == 0x60 ? tr : tr + 10;
        static const uint8_t nt[4] = {0x01, 0x20, 0x03, 0x45}; /* a fixed tag nonce */
        memcpy(s_mc_nt, nt, 4);
        crypto1_init(&s_mc, key, s_tag.id.uid, s_mc_nt);
        memcpy(tx, nt, 4);
        *flags = HAL_NFC_CRC;
        s_mc_phase = 1;
        return 32;
    }
    if (s_mc_phase == 1 && rx_bits >= 8 * 9) {
        /* {nR}{aR}: nR's bits are fed into the LFSR as deciphered; aR is pure keystream.
         * A parity bit follows each byte (enciphered with crypto1_peek, not re-clocked). */
        int o = 0;
        uint8_t nr[4], ar_got[4];
        for (int i = 0; i < 4; i++) { /* {nR} */
            uint8_t v = 0;
            for (int b = 0; b < 8; b++) {
                uint8_t p = rx[o++] ^ crypto1_peek(&s_mc);
                crypto1_bit(&s_mc, p, false); /* clock feeding the plaintext bit */
                v |= (uint8_t)(p << b);
            }
            o++; /* parity */
            nr[i] = v;
        }
        for (int i = 0; i < 4; i++) { /* {aR} */
            uint8_t v = 0;
            for (int b = 0; b < 8; b++) {
                v |= (uint8_t)((rx[o++] ^ crypto1_bit(&s_mc, 0, false)) << b);
            }
            o++;
            ar_got[i] = v;
        }
        (void)nr;
        uint8_t ar_want[4];
        crypto1_nonce_next(s_mc_nt, 64, ar_want);
        *flags = HAL_NFC_RAW;
        if (memcmp(ar_got, ar_want, 4) != 0) {
            s_mc_phase = 0;
            return 0; /* wrong key: no answer */
        }
        uint8_t at[4];
        crypto1_nonce_next(s_mc_nt, 96, at);
        int ob = 0;
        for (int i = 0; i < 4; i++) { /* {aT}, enciphered */
            uint8_t par = 1;
            for (int b = 0; b < 8; b++) {
                uint8_t bit = (at[i] >> b) & 1;
                tx[ob++] = bit ^ crypto1_bit(&s_mc, 0, false);
                par ^= bit;
            }
            tx[ob++] = par ^ crypto1_peek(&s_mc);
        }
        s_mc_phase = 2;
        return ob;
    }
    if (s_mc_phase == 2 && rx_bits >= 4 * 9) {
        /* An enciphered command: READ (0x30, block, CRC). Decipher 4 bytes. */
        uint8_t cmd[4];
        int o = 0;
        for (int i = 0; i < 4; i++) {
            uint8_t v = 0;
            for (int b = 0; b < 8; b++) {
                v |= (uint8_t)((rx[o++] ^ crypto1_bit(&s_mc, 0, false)) << b);
            }
            o++;
            cmd[i] = v;
        }
        *flags = HAL_NFC_RAW;
        if (cmd[0] != 0x30 || cmd[1] >= 64) {
            return 0;
        }
        uint8_t out[18];
        memcpy(out, s_card + cmd[1] * 16, 16);
        uint16_t crc = fake_crc_a(out, 16);
        out[16] = (uint8_t)crc;
        out[17] = (uint8_t)(crc >> 8);
        int ob = 0;
        for (int i = 0; i < 18; i++) { /* 16 data + CRC, enciphered */
            uint8_t par = 1;
            for (int b = 0; b < 8; b++) {
                uint8_t bit = (out[i] >> b) & 1;
                tx[ob++] = bit ^ crypto1_bit(&s_mc, 0, false);
                par ^= bit;
            }
            tx[ob++] = par ^ crypto1_peek(&s_mc);
        }
        return ob;
    }
    return 0;
}

static int payment_respond(const uint8_t *rx, int n, uint8_t *tx, unsigned *flags)
{
    static const uint8_t ppse[] = "2PAY.SYS.DDF01";
    *flags = HAL_NFC_CRC;
    if (rx[0] == 0xe0) {
        const uint8_t ats[] = {0x05, 0x78, 0x80, 0x70, 0x00};
        memcpy(tx, ats, sizeof(ats));
        return (int)sizeof(ats) * 8;
    }
    if ((rx[0] & 0xf7) == 0xc2) {
        tx[0] = rx[0];
        return 8;
    }
    if ((rx[0] & 0xe2) != 0x02 || n < 5) {
        return 0;
    }
    tx[0] = rx[0] & 0x03;
    tx[0] |= 0x02;
    const uint8_t *c = rx + 1;
    bool ok = n >= 6 + 14 && c[1] == 0xa4 && c[2] == 0x04 && c[4] == 14 && !memcmp(c + 5, ppse, 14);
    tx[1] = ok ? 0x90 : 0x6a;
    tx[2] = ok ? 0x00 : 0x82;
    return 3 * 8;
}

void nfc_fake_put(const nfc_tag_t *t)
{
    s_tag = *t;
    nfc_emu_init(&s_emu, &s_tag, false);
    s_present = true;
    if (s_off && s_wake) {
        evt_post_ctl(EVT_NFC, HAL_NFC_EV_WOKE, 0); /* the chip's wake-up mode saw it */
    }
}

void nfc_fake_set_off(bool off)
{
    s_off = off;
}

void nfc_fake_away(void)
{
    s_present = false;
}

const nfc_tag_t *nfc_fake_tag(void)
{
    return s_present ? &s_tag : NULL;
}

int nfc_fake_phone_read(nfc_tag_t *out)
{
    if (!s_fn) {
        return NFC_E_NONE;
    }
    evt_post_ctl(EVT_NFC, HAL_NFC_EV_FIELD, 1);
    s_loop = true;
    int rc = nfc_read(out);
    s_loop = false;
    evt_post_ctl(EVT_NFC, HAL_NFC_EV_SELECTED, 0);
    evt_post_ctl(EVT_NFC, HAL_NFC_EV_FIELD, 0);
    return rc;
}

int nfc_fake_phone_write(const uint8_t *msg, uint32_t len)
{
    if (!s_fn) {
        return NFC_E_NONE;
    }
    evt_post_ctl(EVT_NFC, HAL_NFC_EV_FIELD, 1);
    s_loop = true;
    int rc = nfc_write_ndef(msg, len);
    s_loop = false;
    evt_post_ctl(EVT_NFC, HAL_NFC_EV_SELECTED, 0);
    evt_post_ctl(EVT_NFC, HAL_NFC_EV_FIELD, 0);
    return rc;
}

bool nfc_fake_wake_armed(void)
{
    return s_wake;
}

/* ---- HAL ------------------------------------------------------------------------------- */

bool hal_nfc_present(void)
{
    return true;
}

int hal_nfc_poll(unsigned techs, hal_nfc_target_t *out)
{
    if (s_loop) {
        if (!(techs & HAL_NFC_A)) {
            return 0;
        }
        *out = s_as;
        unsigned fl = 0;
        uint8_t none[4];
        s_fn(s_ctx, NULL, 0, none, sizeof(none), &fl); /* selected again: start over */
        return 1;
    }
    if (!s_present || !(techs & s_tag.id.tech)) {
        return 0;
    }
    *out = s_tag.id;
    nfc_emu_init(&s_emu, &s_tag, false); /* a new selection: protocol state starts over */
    s_mc_phase = 0;
    return 1;
}

int hal_nfc_transceive(const uint8_t *tx, int tx_bits, uint8_t *rx, int rx_cap, unsigned flags,
                       int timeout_ms)
{
    (void)timeout_ms;
    unsigned fl = flags;
    int bits;
    if (s_loop) {
        bits = s_fn(s_ctx, tx, tx_bits, rx, rx_cap, &fl);
    } else if (!s_present) {
        return HAL_NFC_E_TIMEOUT;
    } else if (s_tag.kind == NFC_K_SECURE) {
        bits = payment_respond(tx, tx_bits / 8, rx, &fl);
    } else if (s_tag.kind == NFC_K_CLASSIC) {
        bits = classic_respond(tx, tx_bits / 8, tx_bits, rx, &fl);
    } else {
        bits = nfc_emu_respond(&s_emu, tx, tx_bits, rx, rx_cap, &fl);
    }
    return bits > 0 ? bits : HAL_NFC_E_TIMEOUT;
}

bool hal_nfc_listen(const hal_nfc_target_t *as, hal_nfc_responder_t fn, void *ctx)
{
    if (!as || as->tech != HAL_NFC_A || !fn || (as->uid_len != 4 && as->uid_len != 7)) {
        return false; /* as the board: the chip emulates 4- and 7-byte UIDs */
    }
    s_as = *as;
    s_fn = fn;
    s_ctx = ctx;
    LOG_I("nfc", "acting as a tag");
    return true;
}

void hal_nfc_off(void)
{
    if (s_fn) {
        LOG_I("nfc", "off");
    }
    s_fn = NULL;
    s_ctx = NULL;
}

void hal_nfc_set_wake(bool on)
{
    s_wake = on;
}
