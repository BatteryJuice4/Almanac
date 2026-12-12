/*
 * kbd.c — the keyboard sled (kbd.h, docs/keyboard.md).
 */
#include "os/kbd.h"

#include "hal.h"
#include "os/part.h"
#include "os/hidkey.h"

#define TAG "kbd"

static kbd_rx_t s_rx;
static kbd_info_t s_info;
static bool s_has_info;
static uint8_t s_seq;
static int s_leds = -1; /* the light last sent; -1: not yet */
static bool s_mine;     /* the module that is in (or was, until EXP_EV_REMOVED) is the sled */

bool kbd_present(void)
{
    return part_src(PDA_FEAT_KEYBOARD) != PDA_HERE_NO;
}

const kbd_info_t *kbd_info(void)
{
    return kbd_present() && s_has_info ? &s_info : NULL;
}

unsigned kbd_bad_frames(void)
{
    return s_rx.bad;
}

static void send(uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[KBD_FRAME_MAX];
    int n = kbd_frame(type, s_seq++, p, len, f);
    if (n > 0 && kbd_present() && part_powered(PDA_FEAT_KEYBOARD)) {
        part_uart_write(PDA_FEAT_KEYBOARD, f, n);
    }
}

static void hello(void)
{
    uint8_t v = KBD_PROTO_VERSION;
    s_leds = -1;
    send(KBD_HELLO, &v, 1);
}

void kbd_sleep(void)
{
    if (kbd_present()) {
        send(KBD_SLEEP, NULL, 0);
        LOG_I(TAG, "sled told: the next key wakes the PDA");
    }
}

void kbd_wake(void)
{
    if (kbd_present()) {
        hello();
    }
}

/* The Caps Lock light follows the PDA's Caps Lock (a Bluetooth keyboard's too). */
static void leds(void)
{
    int bits = hidkey_caps() ? KBD_LED_CAPS : 0;
    if (bits != s_leds) {
        s_leds = bits;
        uint8_t b = (uint8_t)bits;
        send(KBD_LEDS, &b, 1);
    }
}

static void frame(void)
{
    switch (s_rx.type) {
    case KBD_REPORT:
        hidkey_report_resent(s_rx.payload, s_rx.len, hal_time_ms(), KBD_STALE_MS);
        break;
    case KBD_INFO:
        if (kbd_unpack_info(s_rx.payload, s_rx.len, &s_info)) {
            s_has_info = true;
            LOG_I(TAG, "sled \"%s\", layout %u, %u keys, link v%u", s_info.firmware, s_info.layout,
                  s_info.keys, s_info.version);
        }
        break;
    default:
        break; /* a newer sled's message: ignored */
    }
}

static void read_uart(void)
{
    uint8_t buf[64];
    int n;
    while ((n = part_uart_read(PDA_FEAT_KEYBOARD, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            if (kbd_rx_byte(&s_rx, buf[i])) {
                frame();
            }
        }
    }
    leds();
}

bool kbd_handle(const evt_t *e)
{
    if (!part_news(e)) {
        return false;
    }
    if (part_event(e, PDA_FEAT_KEYBOARD) == EXP_EV_REMOVED) {
        if (s_mine) {
            hidkey_reset(); /* nothing stays held */
            LOG_I(TAG, "sled taken out");
        }
        s_mine = s_has_info = false;
        return false;
    }
    if (!kbd_present()) {
        return false;
    }
    switch (part_event(e, PDA_FEAT_KEYBOARD)) {
    case EXP_EV_READY:
        kbd_rx_init(&s_rx);
        s_has_info = false;
        s_mine = true;
        hello();
        return false;
    case HAL_EXP_EV_UART:
        read_uart();
        return true;
    case HAL_EXP_EV_INT:
        /* The sled pulls INT only to wake the PDA. Awake already (a tap woke it while the
         * sled slept and missed the greeting): greet it again. */
        hello();
        return true;
    default:
        return false;
    }
}
