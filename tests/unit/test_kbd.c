/* test_kbd.c — the keyboard sled (docs/keyboard.md): its link (os/kbd_proto.c), its
 * layout and behaviour (modules/keyboard/src/keymap.c, sled.c) and what the PDA types
 * from it (os/hidkey.c): every character on the keys, Shift, Fn, Caps Lock, rollover,
 * resent reports, a lost release, sleeping and waking, and broken frames. */
#include <string.h>

#include "keymap.h"
#include "os/evt.h"
#include "os/hidkey.h"
#include "os/kbd_proto.h"
#include "sled.h"
#include "test.h"

/* ---- A sled wired to a PDA-side decoder -------------------------------------------- */

static kbd_rx_t g_rx;          /* the PDA's decoder */
static int g_reports, g_infos; /* frames the PDA got */
static uint8_t g_last[KBD_REPORT_LEN];
static int g_wakes;
static uint8_t g_leds;
static uint32_t g_now;
static bool g_to_hidkey = true; /* reports go on to hidkey */

static void hw_send(void *ctx, const uint8_t *d, int n)
{
    (void)ctx;
    for (int i = 0; i < n; i++) {
        if (!kbd_rx_byte(&g_rx, d[i])) {
            continue;
        }
        if (g_rx.type == KBD_REPORT && g_rx.len == KBD_REPORT_LEN) {
            g_reports++;
            memcpy(g_last, g_rx.payload, KBD_REPORT_LEN);
            if (g_to_hidkey) {
                hidkey_report_resent(g_rx.payload, g_rx.len, g_now, KBD_STALE_MS);
            }
        } else if (g_rx.type == KBD_INFO) {
            g_infos++;
        }
    }
}

static void hw_wake(void *ctx)
{
    (void)ctx;
    g_wakes++;
}

static void hw_leds(void *ctx, uint8_t bits)
{
    (void)ctx;
    g_leds = bits;
}

static sled_t g_sled;

static void fresh(void)
{
    evt_init();
    hidkey_reset();
    kbd_rx_init(&g_rx);
    g_reports = g_infos = g_wakes = 0;
    g_leds = 0;
    g_now = 1000;
    sled_hw_t hw = {hw_send, hw_wake, hw_leds, NULL};
    sled_init(&g_sled, &hw);
}

/* The PDA sends a message to the sled. */
static void pda_says(uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[KBD_FRAME_MAX];
    int n = kbd_frame(type, 0, p, len, f);
    sled_rx(&g_sled, f, n, g_now);
}

static uint64_t bit(int k)
{
    return (uint64_t)1 << k;
}

static void keys(uint64_t down)
{
    g_now += 20;
    sled_keys(&g_sled, down, g_now);
}

/* Drains the event queue; returns the characters typed (EVT_CHAR) as a string. */
static const char *typed(void)
{
    static char out[128];
    int n = 0;
    evt_t e;
    while (evt_poll(&e)) {
        if (e.type == EVT_CHAR && n < (int)sizeof(out) - 1) {
            out[n++] = (char)e.key.code;
        }
    }
    out[n] = '\0';
    return out;
}

/* Types ch as a person would on the sled (layer key, key, key up, layer key up). */
static void type_char(unsigned ch)
{
    bool fn, shift;
    int k = keymap_for_char(ch, &fn, &shift);
    CHECK(k >= 0);
    uint64_t layer = fn ? bit(KEYMAP_FN) : shift ? bit(KEYMAP_SHIFT) : 0;
    if (layer) {
        keys(layer);
    }
    keys(layer | bit(k));
    if (layer) {
        keys(layer);
    }
    keys(0);
}

/* ---- The link ---------------------------------------------------------------------- */

static void test_proto(void)
{
    uint8_t f[KBD_FRAME_MAX], p[KBD_PAYLOAD_MAX];
    static const uint8_t r[KBD_REPORT_LEN] = {0x02, 0, 0x04, 0x05};
    int n = kbd_frame(KBD_REPORT, 7, r, sizeof(r), f);
    CHECK_EQ(n, 15);
    CHECK_EQ(f[0], KBD_SYNC);
    CHECK_EQ(f[1], 10); /* type + seq + 8 */
    kbd_rx_t rx;
    kbd_rx_init(&rx);
    bool got = false;
    for (int i = 0; i < n; i++) {
        got = kbd_rx_byte(&rx, f[i]);
    }
    CHECK(got && rx.type == KBD_REPORT && rx.seq == 7 && rx.len == 8 && !memcmp(rx.payload, r, 8));
    CHECK_EQ(kbd_frame(KBD_REPORT, 0, p, KBD_PAYLOAD_MAX + 1, f), -1);
    CHECK_EQ(kbd_frame(KBD_SLEEP, 0, NULL, 0, f), 7);

    /* Any one byte changed: that frame is refused, and the decoder is back in step within
     * the next three good frames (a length made longer can swallow the next frame and the
     * sync byte of the one after; the sled's resent report makes up for them). */
    n = kbd_frame(KBD_REPORT, 1, r, sizeof(r), f);
    for (int at = 1; at < n; at++) {
        for (int flip = 1; flip < 256; flip <<= 1) {
            uint8_t bad[KBD_FRAME_MAX];
            memcpy(bad, f, (size_t)n);
            bad[at] ^= (uint8_t)flip;
            kbd_rx_init(&rx);
            int wrong = 0, good = 0;
            for (int i = 0; i < n; i++) {
                wrong += kbd_rx_byte(&rx, bad[i]);
            }
            for (int again = 0; again < 3; again++) {
                for (int i = 0; i < n; i++) {
                    good += kbd_rx_byte(&rx, f[i]) && rx.type == KBD_REPORT && rx.seq == 1;
                }
            }
            CHECK_EQ(wrong, 0);
            CHECK(good >= 1);
        }
    }
    /* A length too big for the decoder is refused at once. */
    kbd_rx_init(&rx);
    static const uint8_t huge[] = {KBD_SYNC, 0xFF, 0x00};
    for (unsigned i = 0; i < sizeof(huge); i++) {
        CHECK(!kbd_rx_byte(&rx, huge[i]));
    }
    CHECK_EQ(rx.bad, 1u);

    /* INFO */
    kbd_info_t in = {.version = 1, .layout = KBD_LAYOUT_THUMB40, .keys = 39}, out;
    memcpy(in.firmware, "sled 1.0", 9);
    n = kbd_pack_info(&in, p);
    CHECK(kbd_unpack_info(p, n, &out) && out.keys == 39 && !strcmp(out.firmware, "sled 1.0"));
    CHECK(!kbd_unpack_info(p, n - 1, &out));
    memset(p + 3, 'A', KBD_FIRMWARE_MAX); /* no NUL when full */
    p[4] = 0x07;
    CHECK(kbd_unpack_info(p, n, &out) && strlen(out.firmware) == KBD_FIRMWARE_MAX &&
          out.firmware[1] == '?');
}

/* ---- The layout -------------------------------------------------------------------- */

static void test_keymap(void)
{
    CHECK_EQ(keymap_find("q"), 0);
    CHECK_EQ(keymap_find("FN"), KEYMAP_FN);
    CHECK_EQ(keymap_find("shift"), KEYMAP_SHIFT);
    CHECK_EQ(keymap_find("Right"), 38);
    CHECK_EQ(keymap_find(""), -1);
    CHECK_EQ(keymap_find("tab"), -1);
    CHECK_EQ(keymap_get(39, false).usage, 0); /* the spare position */
    CHECK_EQ(keymap_get(40, true).usage, 0);
    /* No two keys of a layer type the same usage with the same Shift (Del, Enter, Space,
     * Home, Menu and the arrows are on both layers, at the same key). */
    for (int a = 0; a < KEYMAP_USED; a++) {
        for (int b = a + 1; b < KEYMAP_USED; b++) {
            for (int l = 0; l < 2; l++) {
                keymap_key_t x = keymap_get(a, l), y = keymap_get(b, l);
                CHECK(!x.usage || x.usage != y.usage || x.shift != y.shift);
            }
        }
    }
}

/* Every character on the keys, through the sled, the wire and hidkey. */
static void test_every_char(void)
{
    static const char all[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                              "0123456789@#$%&*-+=():;\"'/?!,. \n\b";
    fresh();
    pda_says(KBD_HELLO, (const uint8_t[]){KBD_PROTO_VERSION}, 1);
    CHECK_EQ(g_infos, 1);
    for (const char *c = all; *c; c++) {
        type_char((unsigned char)*c);
        char want[2] = {*c, '\0'};
        const char *got = typed();
        if (strcmp(got, want) != 0) {
            fprintf(stderr, "typing 0x%02x gave \"%s\"\n", (unsigned char)*c, got);
            CHECK(0);
        }
    }
    bool fn, shift;
    CHECK_EQ(keymap_for_char('~', &fn, &shift), -1); /* not on the keys */
}

/* ---- Behaviour --------------------------------------------------------------------- */

static void test_layers(void)
{
    fresh();
    /* A key keeps the character it went down with: Fn let go first does not change it. */
    keys(bit(KEYMAP_FN));
    keys(bit(KEYMAP_FN) | bit(0)); /* Fn + q = 1 */
    keys(bit(0));                  /* Fn up, q still down */
    CHECK_EQ(g_last[2], 0x1E);
    keys(bit(0) | bit(1)); /* w, plain */
    CHECK(g_last[2] == 0x1E && g_last[3] == 0x1A && g_last[0] == 0);
    keys(0);
    CHECK_EQ(strcmp(typed(), "1w"), 0);

    /* Shift alone: the Shift bit only; Shift + a; Fn + Shift = Caps Lock. */
    keys(bit(KEYMAP_SHIFT));
    CHECK(g_last[0] == 0x02 && g_last[2] == 0);
    keys(bit(KEYMAP_SHIFT) | bit(10));
    CHECK(g_last[0] == 0x02 && g_last[2] == 0x04);
    keys(0);
    keys(bit(KEYMAP_FN));
    keys(bit(KEYMAP_FN) | bit(KEYMAP_SHIFT));
    CHECK_EQ(g_last[2], 0x39);
    keys(0);
    CHECK(hidkey_caps());
    type_char('a');
    CHECK_EQ(strcmp(typed(), "AA"), 0);
    keys(bit(KEYMAP_FN));
    keys(bit(KEYMAP_FN) | bit(KEYMAP_SHIFT));
    keys(0);
    CHECK(!hidkey_caps());

    /* Fn alone sends nothing. */
    int before = g_reports;
    keys(bit(KEYMAP_FN));
    keys(0);
    CHECK_EQ(g_reports, before);

    /* Seven keys: ErrorRollOver, and nothing is typed for it. */
    uint64_t seven = 0;
    for (int k = 0; k < 7; k++) {
        seven |= bit(k);
        keys(seven);
    }
    CHECK(g_last[2] == 0x01 && g_last[7] == 0x01);
    keys(0);
    CHECK_EQ(strcmp(typed(), "qwerty"), 0); /* the first six, as they went down */
}

static void test_resend_and_stale(void)
{
    fresh();
    /* Left held: the report goes again every KBD_RESEND_MS; the repeat is not restarted. */
    keys(bit(35)); /* Left */
    int sent = g_reports;
    CHECK_EQ(sled_next_ms(&g_sled, g_now), KBD_RESEND_MS);
    int lefts = 0;
    for (int t = 0; t < 1000; t += 10) {
        g_now += 10;
        if (sled_next_ms(&g_sled, g_now) == 0) {
            sled_tick(&g_sled, g_now);
        }
        int32_t due = hidkey_next_ms(g_now);
        if (due == 0) {
            hidkey_tick(g_now);
        }
        evt_t e;
        while (evt_poll(&e)) {
            lefts += e.type == EVT_KEY_DOWN && e.key.code == KEY_LEFT;
        }
    }
    CHECK_EQ(g_reports - sent, 1000 / KBD_RESEND_MS);
    CHECK_EQ(lefts, 9); /* the press, then repeats at 500, 570 ... 990 ms */

    /* The release is lost: the PDA lets go KBD_STALE_MS after the last report. */
    g_to_hidkey = false;
    keys(0);
    g_to_hidkey = true;
    CHECK_EQ(sled_next_ms(&g_sled, g_now), -1); /* nothing held: nothing to resend */
    int ups = 0, after = 0;
    for (int t = 0; t < 2000; t += 10) {
        g_now += 10;
        if (hidkey_next_ms(g_now) == 0) {
            hidkey_tick(g_now);
        }
        evt_t e;
        while (evt_poll(&e)) {
            ups += e.type == EVT_KEY_UP && e.key.code == KEY_LEFT;
            after += e.type == EVT_KEY_DOWN;
        }
    }
    CHECK_EQ(ups, 1);
    CHECK(after > 0 && after <= KBD_STALE_MS / HIDKEY_REPEAT_MS + 1);
    CHECK_EQ(hidkey_next_ms(g_now), -1);

    /* A Bluetooth keyboard's reports (hidkey_report) are never let go by time. */
    evt_init();
    uint8_t r[HIDKEY_REPORT_LEN] = {0, 0, HIDKEY_USAGE_ENTER};
    hidkey_report_at(r, sizeof(r), g_now);
    CHECK_EQ(hidkey_next_ms(g_now), -1); /* Enter does not repeat, and no time limit */
}

static void test_sleep(void)
{
    fresh();
    pda_says(KBD_LEDS, (const uint8_t[]){KBD_LED_CAPS}, 1);
    CHECK_EQ(g_leds, KBD_LED_CAPS);
    keys(bit(0)); /* q held while the PDA turns off */
    pda_says(KBD_SLEEP, NULL, 0);
    CHECK_EQ(g_leds, 0);
    keys(0);
    CHECK_EQ(g_wakes, 0); /* letting go wakes nothing */
    int sent = g_reports;
    keys(bit(1)); /* w: wakes the PDA, is not sent */
    CHECK_EQ(g_wakes, 1);
    CHECK_EQ(g_reports, sent);
    pda_says(KBD_HELLO, (const uint8_t[]){KBD_PROTO_VERSION}, 1); /* the PDA restarted */
    CHECK_EQ(g_infos, 1);
    keys(bit(1) | bit(2)); /* still muted until every key is up */
    CHECK_EQ(g_reports, sent);
    CHECK_EQ(sled_next_ms(&g_sled, g_now), -1);
    keys(0);
    typed();
    type_char('z');
    CHECK_EQ(strcmp(typed(), "z"), 0);

    /* Asleep and woken by a key let go before the PDA answers: the next key types. */
    pda_says(KBD_SLEEP, NULL, 0);
    keys(bit(3));
    keys(0);
    pda_says(KBD_HELLO, (const uint8_t[]){KBD_PROTO_VERSION}, 1);
    type_char('x');
    CHECK_EQ(strcmp(typed(), "x"), 0);

    /* The PDA woke by a tap: its first words (here the Caps Lock light) end the sled's
     * sleep, without a key or a KBD_HELLO; a key held then waits until it is let go. */
    pda_says(KBD_SLEEP, NULL, 0);
    keys(bit(4));
    CHECK_EQ(g_wakes, 3);
    pda_says(KBD_LEDS, (const uint8_t[]){0}, 1);
    keys(bit(4) | bit(5));
    keys(0);
    type_char('t');
    CHECK_EQ(strcmp(typed(), "t"), 0);
    /* The MCU's RX edge alone (bytes missed in standby) does the same. */
    pda_says(KBD_SLEEP, NULL, 0);
    sled_pda_talks(&g_sled);
    type_char('u');
    CHECK_EQ(strcmp(typed(), "u"), 0);
    CHECK_EQ(g_wakes, 3);

    /* Unknown messages from a newer PDA are ignored. */
    pda_says(0x55, (const uint8_t[]){1, 2, 3}, 3);
    type_char('y');
    CHECK_EQ(strcmp(typed(), "y"), 0);
}

int main(void)
{
    test_proto();
    test_keymap();
    test_every_char();
    test_layers();
    test_resend_and_stale();
    test_sleep();
    TEST_MAIN_END();
}
