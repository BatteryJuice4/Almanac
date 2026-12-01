#include "os/mifare.h"

#include <string.h>

#include "hal.h"
#include "os/fs.h"

#define TAG "mifare"

/* ---- Crypto-1 (published cipher; interoperability, see mifare.h) ------------------------ */

/* The LFSR feedback taps and the nonlinear filter, from the paper. Bits are LSB-first in
 * transmission order: a byte b contributes bits b0..b7. */
static const int FB[] = {0, 5, 9, 10, 12, 14, 15, 17, 19, 24, 25, 27, 29, 35, 39, 41, 42, 43};

static uint8_t fa(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    return (uint8_t)(((a | b) ^ (a & d)) ^ (c & ((a ^ b) | d)));
}
static uint8_t fb_(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    return (uint8_t)(((a & b) | c) ^ ((a ^ b) & (c | d)));
}
static uint8_t fc(uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint8_t e)
{
    return (uint8_t)((a | ((b | e) & (d ^ e))) ^ ((a ^ (b & d)) & ((c ^ d) | (b & e))));
}

/* The filter output for the current state. */
static uint8_t filter(const uint8_t *x)
{
    return fc(fa(x[9], x[11], x[13], x[15]), fb_(x[17], x[19], x[21], x[23]),
              fb_(x[25], x[27], x[29], x[31]), fa(x[33], x[35], x[37], x[39]),
              fb_(x[41], x[43], x[45], x[47]));
}

uint8_t crypto1_bit(crypto1_t *c, uint8_t in, bool fb)
{
    uint8_t ks = filter(c->s);
    uint8_t f = 0;
    for (unsigned i = 0; i < sizeof(FB) / sizeof(FB[0]); i++) {
        f ^= c->s[FB[i]];
    }
    f ^= (uint8_t)(in & 1);
    if (fb) {
        f ^= ks; /* the handshake mixes the keystream back in */
    }
    memmove(c->s, c->s + 1, 47);
    c->s[47] = f & 1;
    return ks;
}

uint8_t crypto1_byte(crypto1_t *c)
{
    uint8_t b = 0;
    for (int i = 0; i < 8; i++) {
        b |= (uint8_t)(crypto1_bit(c, 0, false) << i);
    }
    return b;
}

uint8_t crypto1_peek(const crypto1_t *c)
{
    return filter(c->s);
}

void crypto1_init(crypto1_t *c, const uint8_t key[6], const uint8_t uid[4], const uint8_t nt[4])
{
    for (int i = 0; i < 48; i++) {
        c->s[i] = (key[i / 8] >> (i % 8)) & 1;
    }
    for (int i = 0; i < 32; i++) {
        uint8_t u = (uid[i / 8] >> (i % 8)) & 1;
        uint8_t n = (nt[i / 8] >> (i % 8)) & 1;
        crypto1_bit(c, u ^ n, false);
    }
}

void crypto1_nonce_next(const uint8_t nt[4], int k, uint8_t out[4])
{
    uint8_t x[32];
    for (int i = 0; i < 32; i++) {
        x[i] = (nt[i / 8] >> (i % 8)) & 1;
    }
    for (int s = 0; s < k; s++) {
        uint8_t f = x[16] ^ x[18] ^ x[19] ^ x[21]; /* the 16-bit nonce LFSR (x16+x14+x13+x11+1) */
        memmove(x, x + 1, 31);
        x[31] = f & 1;
    }
    memset(out, 0, 4);
    for (int i = 0; i < 32; i++) {
        out[i / 8] |= (uint8_t)(x[i] << (i % 8));
    }
}

/* ---- Default keys ---------------------------------------------------------------------- */

/* The factory/transport keys blank cards and many products ship with. Public knowledge
 * (printed in NXP's own application notes); trying them reads only cards still using them. */
static const uint8_t s_default[][6] = {
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff}, {0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5},
    {0xd3, 0xf7, 0xd3, 0xf7, 0xd3, 0xf7}, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0xa0, 0xb0, 0xc0, 0xd0, 0xe0, 0xf0}, {0xa1, 0xb1, 0xc1, 0xd1, 0xe1, 0xf1},
    {0x4d, 0x3a, 0x99, 0xc3, 0x51, 0xdd}, {0x1a, 0x98, 0x2c, 0x7e, 0x45, 0x9a},
    {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff}, {0x00, 0x00, 0x00, 0x00, 0x00, 0x01},
    {0xb5, 0xff, 0x67, 0xcb, 0xa9, 0x51}, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
};

void mifare_keys_add(mifare_keys_t *k, const uint8_t key[6])
{
    for (int i = 0; i < k->count; i++) {
        if (!memcmp(k->keys[i], key, 6)) {
            return;
        }
    }
    if (k->count < MIFARE_KEYS_MAX) {
        memcpy(k->keys[k->count++], key, 6);
    }
}

void mifare_keys_default(mifare_keys_t *k)
{
    for (unsigned i = 0; i < sizeof(s_default) / sizeof(s_default[0]); i++) {
        mifare_keys_add(k, s_default[i]);
    }
}

/* One hex nibble, or -1. */
static int hexval(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

void mifare_keys_load(mifare_keys_t *k)
{
    char buf[2048];
    int n = fs_read_file(FS_DATA_DIR "/nfc/keys.txt", buf, sizeof(buf) - 1);
    if (n <= 0) {
        return;
    }
    buf[n] = '\0';
    for (char *line = buf; *line;) {
        char *nl = line;
        while (*nl && *nl != '\n') nl++;
        char saved = *nl;
        *nl = '\0';
        uint8_t key[MIFARE_KEY_LEN];
        int d = 0;
        for (char *p = line; *p && *p != '#' && d < MIFARE_KEY_LEN * 2; p++) {
            int v = hexval(*p);
            if (v >= 0) {
                if (d & 1) key[d / 2] = (uint8_t)((key[d / 2] << 4) | v);
                else key[d / 2] = (uint8_t)v;
                d++;
            }
        }
        if (d == MIFARE_KEY_LEN * 2) {
            mifare_keys_add(k, key);
        }
        if (!saved) break;
        line = nl + 1;
    }
}

/* ---- Card geometry --------------------------------------------------------------------- */

/* A Classic card's sectors: 1K has 16 sectors of 4 blocks; 4K adds 8 of the earlier
 * size and 8 of 16 blocks. A sector's first block, and how many it has. */
static int sector_first(int sector)
{
    return sector < 32 ? sector * 4 : 128 + (sector - 32) * 16;
}
static int sector_blocks(int sector)
{
    return sector < 32 ? 4 : 16;
}

/* ---- Talking to the card --------------------------------------------------------------- */

/* ISO 14443-A CRC (poly 0x8408, init 0x6363), little-endian on the wire. */
static uint16_t crc_a(const uint8_t *d, int n)
{
    uint16_t crc = 0x6363;
    for (int i = 0; i < n; i++) {
        uint8_t b = d[i] ^ (uint8_t)(crc & 0xff);
        b ^= (uint8_t)(b << 4);
        crc = (uint16_t)((crc >> 8) ^ ((uint16_t)b << 8) ^ ((uint16_t)b << 3) ^ (b >> 4));
    }
    return crc;
}

/* Even parity of a byte, the bit MIFARE sends after it (the reverse of usual: it is the
 * ISO parity, odd). */
static uint8_t odd_parity(uint8_t b)
{
    uint8_t p = 1;
    for (int i = 0; i < 8; i++) {
        p ^= (b >> i) & 1;
    }
    return p;
}

/* Lays `n` bytes of `data` into a bit buffer with a parity bit after each, each data bit
 * (and parity) XOR the next keystream bit from `c` (NULL = cleartext, parity still added).
 * Returns the number of bits written. */
static int encode(uint8_t *bits, const uint8_t *data, int n, crypto1_t *c)
{
    int o = 0;
    for (int i = 0; i < n; i++) {
        uint8_t p = odd_parity(data[i]);
        for (int b = 0; b < 8; b++) {
            uint8_t bit = (data[i] >> b) & 1;
            if (c) {
                bit ^= crypto1_bit(c, 0, false);
            }
            bits[o++] = bit;
        }
        if (c) {
            p ^= crypto1_peek(c); /* parity uses the next keystream bit, no extra clock */
        }
        bits[o++] = p;
    }
    return o;
}

/* Reads `n` enciphered bytes from a bit buffer (data+parity per byte), deciphering with
 * `c`. Ignores parity. */
static void decode(const uint8_t *bits, uint8_t *out, int n, crypto1_t *c)
{
    int o = 0;
    for (int i = 0; i < n; i++) {
        uint8_t v = 0;
        for (int b = 0; b < 8; b++) {
            uint8_t bit = bits[o++];
            if (c) {
                bit ^= crypto1_bit(c, 0, false);
            }
            v |= (uint8_t)(bit << b);
        }
        o++; /* parity bit (enciphered with crypto1_peek, not checked here) */
        out[i] = v;
    }
}

/* Authenticates sector `sector` with `key` (slot 0 = key A command 0x60, 1 = key B 0x61).
 * Leaves `c` ready for enciphered reads. True on success. */
static bool authenticate(crypto1_t *c, const uint8_t uid[4], int sector, const uint8_t key[6],
                         int slot)
{
    uint8_t cmd[2] = {(uint8_t)(slot ? 0x61 : 0x60), (uint8_t)sector_first(sector)};
    uint8_t rx[64];
    /* The HAL adds the CRC; the nonce that answers has none. */
    int bits = hal_nfc_transceive(cmd, 16, rx, sizeof(rx), HAL_NFC_CRC | HAL_NFC_NO_RX_CRC, 20);
    if (bits < 32) {
        return false; /* no tag nonce */
    }
    uint8_t nt[4] = {rx[0], rx[1], rx[2], rx[3]};
    crypto1_init(c, key, uid, nt);

    /* The reader answers with {nR}{aR}: nR our (fixed) nonce, aR = suc64(nt). nR's bits
     * are fed into the LFSR as they are enciphered; aR is pure keystream. Each byte is
     * followed by its enciphered parity bit. */
    uint8_t nr[4] = {0, 0, 0, 0}, ar[4];
    crypto1_nonce_next(nt, 64, ar);
    uint8_t tx[8 * 9];
    int ob = 0;
    for (int i = 0; i < 4; i++) { /* {nR} */
        uint8_t par = odd_parity(nr[i]);
        for (int b = 0; b < 8; b++) {
            uint8_t bit = (nr[i] >> b) & 1;
            tx[ob++] = bit ^ crypto1_bit(c, bit, false); /* nr bit fed in */
        }
        tx[ob++] = par ^ crypto1_peek(c);
    }
    for (int i = 0; i < 4; i++) { /* {aR} */
        uint8_t par = odd_parity(ar[i]);
        for (int b = 0; b < 8; b++) {
            tx[ob++] = ((ar[i] >> b) & 1) ^ crypto1_bit(c, 0, false);
        }
        tx[ob++] = par ^ crypto1_peek(c);
    }
    uint8_t ans[4 * 9];
    int abits = hal_nfc_transceive(tx, ob, ans, sizeof(ans), HAL_NFC_RAW, 20);
    if (abits < 32) {
        return false;
    }
    uint8_t at_want[4], at_got[4];
    crypto1_nonce_next(nt, 96, at_want);
    decode(ans, at_got, 4, c);
    return !memcmp(at_want, at_got, 4);
}

/* Reads block `block` (already authenticated) into out[16]. */
static bool read_block(crypto1_t *c, int block, uint8_t out[16])
{
    uint8_t cmd[4] = {0x30, (uint8_t)block};
    uint16_t crc = crc_a(cmd, 2);
    cmd[2] = (uint8_t)crc;
    cmd[3] = (uint8_t)(crc >> 8);
    uint8_t bits[4 * 9];
    crypto1_t save = *c;
    int n = encode(bits, cmd, 4, c);
    uint8_t rx[18 * 9];
    int rb = hal_nfc_transceive(bits, n, rx, sizeof(rx), HAL_NFC_RAW, 20);
    if (rb < 18 * 9) {
        *c = save;
        return false;
    }
    uint8_t full[18]; /* 16 data + 2 CRC: decode all so the keystream stays in step */
    decode(rx, full, 18, c);
    memcpy(out, full, 16);
    return true;
}

int mifare_read(nfc_tag_t *t, const mifare_keys_t *keys)
{
    const uint8_t *uid = t->id.uid; /* a 4-byte UID card (the common case) */
    if (t->id.uid_len != 4) {
        return 0; /* 7-byte UID Classic is rare; not handled yet */
    }
    int sectors = t->units <= 64 ? t->units / 4 : 16 + (t->units - 64) / 16;
    int read = 0;
    for (int sec = 0; sec < sectors; sec++) {
        crypto1_t c;
        bool ok = false;
        int used_slot = 0, used_key = -1;
        for (int slot = 0; slot < 2 && !ok; slot++) {
            for (int k = 0; k < keys->count; k++) {
                /* Each attempt needs the card freshly selected. */
                if (hal_nfc_poll(HAL_NFC_A, &t->id) != 1) {
                    return HAL_NFC_E_TIMEOUT;
                }
                if (authenticate(&c, uid, sec, keys->keys[k], slot)) {
                    ok = true;
                    used_slot = slot;
                    used_key = k;
                    break;
                }
            }
        }
        if (!ok) {
            t->partial = true;
            continue;
        }
        int first = sector_first(sec), nb = sector_blocks(sec);
        crypto1_t cread = c;
        for (int b = 0; b < nb; b++) {
            uint8_t blk[16];
            if (read_block(&cread, first + b, blk)) {
                memcpy(t->mem + (first + b) * 16, blk, 16);
                nfc_tag_set_known(t, first + b, true);
            } else {
                t->partial = true;
            }
        }
        /* Put the working key into the trailer's key slot, as a reader would show it. */
        uint8_t *trailer = t->mem + (first + nb - 1) * 16;
        if (nfc_tag_known(t, first + nb - 1)) {
            memcpy(trailer + (used_slot ? 10 : 0), keys->keys[used_key], 6);
        }
        read++;
    }
    return read;
}
