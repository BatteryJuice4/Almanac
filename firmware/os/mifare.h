/*
 * mifare.h — reading MIFARE Classic cards whose keys we already have (no key recovery).
 *
 * MIFARE Classic protects each sector with two keys (A and B). This reads a card's
 * sectors with a list of keys to try, in order: the factory defaults every blank card
 * ships with, plus any the user has saved. A sector whose key is not in the list stays
 * unread (nfc_tag_known() is false for its blocks); the app says so. Nothing here
 * recovers an unknown key.
 *
 * The cipher (Crypto-1) and the authentication handshake are the published ones
 * ("Dismantling MIFARE Classic", Garcia et al., 2008); this is interoperability code,
 * like libnfc's, not a reimplementation of NXP firmware. It runs over hal_nfc_transceive
 * with HAL_NFC_RAW (the caller supplies the encrypted parity bits).
 */
#ifndef PDA_OS_MIFARE_H
#define PDA_OS_MIFARE_H

#include <stdbool.h>
#include <stdint.h>

#include "os/nfc_tag.h"

#define MIFARE_KEY_LEN 6
#define MIFARE_KEYS_MAX 32 /* keys tried per sector (defaults + the user's) */

typedef struct {
    uint8_t keys[MIFARE_KEYS_MAX][MIFARE_KEY_LEN];
    int count;
} mifare_keys_t;

/* Adds the well-known factory/default keys (deduplicated). */
void mifare_keys_default(mifare_keys_t *k);
/* Adds one key if there is room and it is new. */
void mifare_keys_add(mifare_keys_t *k, const uint8_t key[MIFARE_KEY_LEN]);
/* Adds the keys the user saved in FS_DATA_DIR/nfc/keys.txt (one 12-hex-digit key per
 * line; '#' starts a comment). Missing file: nothing added. */
void mifare_keys_load(mifare_keys_t *k);

/*
 * Reads every block it can from the Classic card in the field into `t` (already found and
 * identified: t->kind == NFC_K_CLASSIC, t->units set). For each sector it tries the keys
 * with key A then key B until one authenticates, then reads that sector's blocks; the key
 * that worked is written into the sector trailer's key slots in `t->mem` (as a real read
 * would show them), and the blocks are marked known. Sectors with no working key are left
 * unread and t->partial is set. Returns the number of sectors read, or a HAL_NFC_E_* error
 * if the card went away. The card must be freshly selected (nfc_read()).
 */
int mifare_read(nfc_tag_t *t, const mifare_keys_t *keys);

/* ---- The cipher, for the simulator's emulated card and the unit test ---- */

typedef struct {
    uint8_t s[48]; /* the 48-bit LFSR, one bit per byte, index 0 = oldest */
} crypto1_t;

/* Starts the cipher for a sector with `key` (6 bytes), feeding uid ^ nt (4 bytes each);
 * returns nothing (the keystream is drawn with crypto1_bit). */
void crypto1_init(crypto1_t *c, const uint8_t key[6], const uint8_t uid[4], const uint8_t nt[4]);
/* One keystream bit; `in` is fed into the LFSR (0 after the handshake), `fb` whether to
 * mix the feedback (the handshake mixes the reader nonce in). */
uint8_t crypto1_bit(crypto1_t *c, uint8_t in, bool fb);
/* A keystream byte (8 crypto1_bit with in=0). */
uint8_t crypto1_byte(crypto1_t *c);
/* The next keystream bit without clocking the LFSR. MIFARE enciphers each byte's parity
 * bit with this (the bit that will encrypt the next data bit); the register is clocked
 * only for data bits. */
uint8_t crypto1_peek(const crypto1_t *c);
/* MIFARE's nonce successor (the LFSR that makes nt advance), k steps. */
void crypto1_nonce_next(const uint8_t nt[4], int k, uint8_t out[4]);

#endif
