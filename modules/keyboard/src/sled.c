/*
 * sled.c — the keyboard sled's behaviour (sled.h).
 */
#include "sled.h"

#include <string.h>

#define U_LSHIFT   0xE1
#define MOD_LSHIFT 0x02
#define ROLLOVER   0x01 /* ErrorRollOver: more than 6 keys */

static void send(sled_t *s, uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[KBD_FRAME_MAX];
    int n = kbd_frame(type, s->seq++, p, len, f);
    if (n > 0 && s->hw.send) {
        s->hw.send(s->hw.ctx, f, n);
    }
}

static void set_leds(sled_t *s, uint8_t bits)
{
    s->leds = bits;
    if (s->hw.leds) {
        s->hw.leds(s->hw.ctx, bits);
    }
}

void sled_init(sled_t *s, const sled_hw_t *hw)
{
    memset(s, 0, sizeof(*s));
    s->hw = *hw;
    kbd_rx_init(&s->rx);
    set_leds(s, 0);
}

static bool held(uint64_t down, int k)
{
    return (down >> k) & 1u;
}

static bool report_empty(const uint8_t *r)
{
    for (int i = 0; i < KBD_REPORT_LEN; i++) {
        if (r[i]) {
            return false;
        }
    }
    return true;
}

static void build(const sled_t *s, uint8_t *r)
{
    memset(r, 0, KBD_REPORT_LEN);
    int n = 0;
    int newest = -1;
    bool phys_shift = false;
    for (int i = 0; i < s->norder; i++) {
        int k = s->order[i];
        uint8_t u = s->usage[k];
        if (u == U_LSHIFT) {
            phys_shift = true;
        } else if (u) {
            if (n == 6) {
                memset(r + 2, ROLLOVER, 6);
                n = 7;
            } else if (n < 6) {
                r[2 + n++] = u;
            }
            newest = k;
        }
    }
    bool shift = newest >= 0 ? s->shift[newest] : phys_shift;
    r[0] = shift ? MOD_LSHIFT : 0;
}

/* Sends the report if it changed. */
static void update(sled_t *s, uint32_t now)
{
    uint8_t r[KBD_REPORT_LEN];
    build(s, r);
    if (memcmp(r, s->report, KBD_REPORT_LEN) != 0) {
        memcpy(s->report, r, KBD_REPORT_LEN);
        send(s, KBD_REPORT, r, KBD_REPORT_LEN);
        s->resend_at = now + KBD_RESEND_MS;
    }
}

/* No key counts as typed: those held now wait (mute) until they are let go. */
static void drop_held(sled_t *s)
{
    s->norder = 0;
    memset(s->usage, 0, sizeof(s->usage));
    memset(s->shift, 0, sizeof(s->shift));
    memset(s->report, 0, sizeof(s->report));
    s->mute = s->down != 0;
}

static void forget(sled_t *s, int k)
{
    for (int i = 0; i < s->norder; i++) {
        if (s->order[i] == k) {
            memmove(s->order + i, s->order + i + 1, (size_t)(s->norder - i - 1));
            s->norder--;
            break;
        }
    }
    s->usage[k] = 0;
    s->shift[k] = false;
}

void sled_keys(sled_t *s, uint64_t down, uint32_t now)
{
    uint64_t mask = ((uint64_t)1 << KEYMAP_USED) - 1;
    down &= mask;
    uint64_t pressed = down & ~s->down, released = s->down & ~down;
    if (s->asleep) {
        if (pressed && s->hw.wake) {
            s->hw.wake(s->hw.ctx); /* the PDA wakes; this key is not typed */
        }
        s->mute = s->mute || pressed;
        s->down = down;
        return;
    }
    for (int k = 0; k < KEYMAP_USED; k++) {
        if (held(released, k)) {
            forget(s, k);
        }
    }
    bool fn = held(down, KEYMAP_FN), shift = held(down, KEYMAP_SHIFT);
    for (int k = 0; k < KEYMAP_USED; k++) {
        if (!held(pressed, k) || k == KEYMAP_FN) {
            continue;
        }
        keymap_key_t key = keymap_get(k, fn);
        s->usage[k] = key.usage;
        /* Fn's characters carry their own Shift; the plain ones take the Shift key's. */
        s->shift[k] = fn ? key.shift : (shift && k != KEYMAP_SHIFT);
        s->order[s->norder++] = (uint8_t)k;
    }
    s->down = down;
    if (s->mute) {
        if (!down) {
            s->mute = false; /* the next key types */
        }
        return;
    }
    update(s, now);
}

void sled_pda_talks(sled_t *s)
{
    if (s->asleep) {
        s->asleep = false;
        drop_held(s);
    }
}

void sled_rx(sled_t *s, const uint8_t *data, int len, uint32_t now)
{
    (void)now;
    for (int i = 0; i < len; i++) {
        sled_pda_talks(s); /* KBD_SLEEP is the PDA's last word before it turns off */
        if (!kbd_rx_byte(&s->rx, data[i])) {
            continue;
        }
        switch (s->rx.type) {
        case KBD_HELLO: {
            /* The PDA has (re)started: it holds no keys. Keys still down (the one that
             * woke it) wait until they are let go. */
            s->asleep = false;
            drop_held(s);
            kbd_info_t info = {
                .version = KBD_PROTO_VERSION, .layout = KBD_LAYOUT_THUMB40, .keys = KEYMAP_USED};
            memcpy(info.firmware, SLED_FIRMWARE, sizeof(SLED_FIRMWARE));
            uint8_t p[KBD_PAYLOAD_MAX];
            send(s, KBD_INFO, p, kbd_pack_info(&info, p));
            break;
        }
        case KBD_SLEEP:
            s->asleep = true;
            drop_held(s);
            set_leds(s, 0); /* no light while the PDA is off */
            break;
        case KBD_LEDS:
            if (s->rx.len >= 1) {
                set_leds(s, s->rx.payload[0]);
            }
            break;
        default:
            break; /* a newer PDA's message: ignored */
        }
    }
}

int32_t sled_next_ms(const sled_t *s, uint32_t now)
{
    if (s->asleep || s->mute || report_empty(s->report)) {
        return -1;
    }
    int32_t left = (int32_t)(s->resend_at - now);
    return left < 0 ? 0 : left;
}

void sled_tick(sled_t *s, uint32_t now)
{
    if (sled_next_ms(s, now) != 0) {
        return;
    }
    send(s, KBD_REPORT, s->report, KBD_REPORT_LEN);
    s->resend_at = now + KBD_RESEND_MS;
}
