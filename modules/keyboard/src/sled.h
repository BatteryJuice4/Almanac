/*
 * sled.h — the keyboard sled's behaviour (docs/keyboard.md), apart from its hardware: it
 * takes the debounced matrix (one bit per key, keymap.h) and the PDA's bytes, and sends
 * boot reports. The firmware (ch32v003/main.c), the simulated sled (sim/kbd_fake.c) and
 * the tests (tests/unit/test_kbd.c) run this same code.
 *
 *   - A report goes out whenever what is held changes, and again every KBD_RESEND_MS
 *     while keys are held (so a frame lost on the wire cannot leave a key stuck).
 *   - Each key's character is chosen when it goes down (Fn and Shift then), so letting
 *     go of Fn first does not change a key still held. The report's Shift bit is the one
 *     the newest key needs: the PDA only reads it for keys that have just gone down.
 *   - Fn + Shift is Caps Lock. Fn and Shift alone send nothing but the Shift bit.
 *   - After KBD_SLEEP, the next key pulls INT (sled_hw_t.wake) to wake the PDA and is not
 *     typed. Anything the PDA sends after KBD_SLEEP means it is awake again (it may have
 *     been woken by a tap, while the sled's MCU was in standby and missed the bytes: the
 *     firmware then calls sled_pda_talks() for the RX pin's edge). Keys held at that
 *     moment are not typed: sending starts once every key is up.
 *   - KBD_HELLO is answered with KBD_INFO. KBD_LEDS sets the Caps Lock light.
 */
#ifndef PDA_MODULES_KBD_SLED_H
#define PDA_MODULES_KBD_SLED_H

#include <stdbool.h>
#include <stdint.h>

#include "keymap.h"
#include "os/kbd_proto.h"

#define SLED_FIRMWARE "sled 1.0"

typedef struct {
    void (*send)(void *ctx, const uint8_t *data, int len); /* bytes to the UART */
    void (*wake)(void *ctx);                               /* pulse INT */
    void (*leds)(void *ctx, uint8_t bits);                 /* KBD_LED_* */
    void *ctx;
} sled_hw_t;

typedef struct {
    sled_hw_t hw;
    uint64_t down;              /* keys held, bit k */
    uint8_t usage[KEYMAP_KEYS]; /* chosen when each went down */
    bool shift[KEYMAP_KEYS];
    uint8_t order[KEYMAP_KEYS]; /* held keys, oldest first */
    int norder;
    uint8_t report[KBD_REPORT_LEN]; /* the last one sent */
    bool asleep;                    /* the PDA said KBD_SLEEP */
    bool mute;                      /* typing waits until every key is up */
    uint32_t resend_at;
    uint8_t seq, leds;
    kbd_rx_t rx;
} sled_t;

void sled_init(sled_t *s, const sled_hw_t *hw);
/* The keys held now (debounced), at now_ms. */
void sled_keys(sled_t *s, uint64_t down, uint32_t now_ms);
/* The PDA is talking (the RX pin woke the MCU from standby): it is awake. */
void sled_pda_talks(sled_t *s);
/* Bytes from the PDA. */
void sled_rx(sled_t *s, const uint8_t *data, int len, uint32_t now_ms);
/* Milliseconds until sled_tick() has work (0: now), or -1: none (the MCU may sleep until
 * a key goes down or a byte comes). */
int32_t sled_next_ms(const sled_t *s, uint32_t now_ms);
void sled_tick(sled_t *s, uint32_t now_ms);

#endif
