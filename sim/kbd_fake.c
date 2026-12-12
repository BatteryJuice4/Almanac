/*
 * kbd_fake.c — a simulated keyboard sled (docs/keyboard.md). It runs the sled's own code
 * (modules/keyboard/src/sled.c and keymap.c) with the simulator's module UART and INT
 * in place of the MCU's pins, so the PDA hears what the real sled would send.
 *
 * Scripts plug it in with `exp insert keyboard` and then:
 *   kbd type WORDS...        types like a person: one key step every STEP_MS (Fn and
 *                            Shift held around the keys that need them); words are joined
 *                            by spaces, \n = Enter, \b = Del, \s = a space. Wait for it.
 *   kbd press KEY[+KEY...]   holds keys down by their names ("q", "fn+q", "shift", "Up")
 *   kbd release              lets every key go
 *   kbd led caps|off         checks the Caps Lock light
 *   kbd drop N               loses the sled's next N frames on the wire
 *   kbd garbage              noise on the wire, and a frame with a wrong CRC
 */
#include "kbd_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "keymap.h"
#include "sim.h"
#include "sled.h"

#define STEP_MS   20 /* between key steps while typing */
#define STEPS_MAX 1024

static bool s_in, s_powered;
static sled_t s_sled;
static uint8_t s_leds;
static int s_drop;
static uint64_t s_steps[STEPS_MAX]; /* keys held at each step */
static int s_nsteps, s_step;
static uint64_t s_step_at;
static uint64_t s_held; /* `kbd press` */

static uint32_t now32(void)
{
    return (uint32_t)hal_time_ms();
}

static void hw_send(void *ctx, const uint8_t *data, int len)
{
    (void)ctx;
    if (s_drop > 0) {
        s_drop--;
        return;
    }
    sim_link_feed(PDA_FEAT_KEYBOARD, data, len); /* lost if the UART is closed, as on the wire */
}

static void hw_wake(void *ctx)
{
    (void)ctx;
    LOG_I("kbd", "sled pulls INT");
    sim_link_int(PDA_FEAT_KEYBOARD);
}

static void hw_leds(void *ctx, uint8_t bits)
{
    (void)ctx;
    s_leds = bits;
}

static void start(void)
{
    sled_hw_t hw = {hw_send, hw_wake, hw_leds, NULL};
    sled_init(&s_sled, &hw);
}

void sim_kbd_plugged(bool on)
{
    s_in = on;
    s_powered = false;
    s_nsteps = s_step = 0;
    s_held = 0;
    s_drop = 0;
    s_leds = 0;
}

bool sim_kbd_on(void)
{
    return s_in && s_powered;
}

void sim_kbd_power(bool on)
{
    if (!s_in || on == s_powered) {
        return;
    }
    s_powered = on;
    s_leds = 0;
    if (on) {
        start();
        sled_keys(&s_sled, s_held, now32()); /* keys held while it starts */
    }
}

void sim_kbd_from_pda(const uint8_t *data, int len)
{
    if (sim_kbd_on()) {
        sled_rx(&s_sled, data, len, now32());
    }
}

int32_t sim_kbd_due_ms(void)
{
    if (!sim_kbd_on()) {
        return -1;
    }
    int32_t due = sled_next_ms(&s_sled, now32());
    if (s_step < s_nsteps) {
        uint64_t now = hal_time_ms();
        int32_t step = s_step_at <= now ? 0 : (int32_t)(s_step_at - now);
        if (due < 0 || step < due) {
            due = step;
        }
    }
    return due;
}

void sim_kbd_tick(void)
{
    if (!sim_kbd_on()) {
        return;
    }
    uint64_t now = hal_time_ms();
    while (s_step < s_nsteps && now >= s_step_at) {
        sled_keys(&s_sled, s_steps[s_step++], (uint32_t)now);
        s_step_at += STEP_MS;
    }
    if (s_step >= s_nsteps) {
        s_nsteps = s_step = 0;
    }
    sled_tick(&s_sled, (uint32_t)now);
}

static bool add_step(uint64_t down)
{
    if (s_nsteps >= STEPS_MAX) {
        return false;
    }
    if (s_nsteps == 0) {
        s_step_at = hal_time_ms() + STEP_MS;
    }
    s_steps[s_nsteps++] = down;
    return true;
}

static uint64_t bit(int k)
{
    return (uint64_t)1 << k;
}

/* The steps that type ch: the layer key down, the key, the key up, the layer key up. */
static bool type_char(unsigned ch, const char **why)
{
    bool fn, shift;
    int k = keymap_for_char(ch, &fn, &shift);
    if (k < 0) {
        static char msg[48];
        snprintf(msg, sizeof(msg), "kbd type: no sled key types '%c'", (char)ch);
        *why = msg;
        return false;
    }
    uint64_t layer = fn ? bit(KEYMAP_FN) : shift ? bit(KEYMAP_SHIFT) : 0;
    bool ok = (!layer || add_step(layer)) && add_step(layer | bit(k)) &&
              (!layer || add_step(layer)) && add_step(0);
    if (!ok) {
        *why = "kbd type: too much typing queued";
    }
    return ok;
}

bool sim_kbd_command(int argc, char **argv, const char **why)
{
    static char msg[80];
    *why = "kbd: unknown command";
    if (!s_in) {
        *why = "kbd: no keyboard sled is plugged in (exp insert keyboard)";
        return false;
    }
    const char *sub = argv[0];
    if (argc >= 2 && !strcmp(sub, "type")) {
        for (int i = 1; i < argc; i++) {
            for (const char *c = argv[i]; *c; c++) {
                unsigned ch = (unsigned char)*c;
                if (ch == '\\' && c[1]) {
                    c++;
                    ch = *c == 'n' ? '\n' : *c == 'b' ? '\b' : *c == 's' ? ' ' : (unsigned char)*c;
                }
                if (!type_char(ch, why)) {
                    return false;
                }
            }
            if (i + 1 < argc && !type_char(' ', why)) {
                return false;
            }
        }
        return true;
    }
    if (argc == 2 && !strcmp(sub, "press")) {
        char names[64];
        snprintf(names, sizeof(names), "%s", argv[1]);
        for (char *tok = strtok(names, "+"); tok; tok = strtok(NULL, "+")) {
            int k = keymap_find(tok);
            if (k < 0) {
                snprintf(msg, sizeof(msg), "kbd press: no key \"%s\"", tok);
                *why = msg;
                return false;
            }
            s_held |= bit(k); /* one at a time, in the order given */
            if (sim_kbd_on()) {
                sled_keys(&s_sled, s_held, now32());
            }
        }
        return true;
    }
    if (argc == 1 && !strcmp(sub, "release")) {
        s_held = 0;
        if (sim_kbd_on()) {
            sled_keys(&s_sled, 0, now32());
        }
        return true;
    }
    if (argc == 2 && !strcmp(sub, "led")) {
        bool want = !strcmp(argv[1], "caps");
        if (want != ((s_leds & KBD_LED_CAPS) != 0)) {
            snprintf(msg, sizeof(msg), "kbd led: the Caps Lock light is %s",
                     s_leds & KBD_LED_CAPS ? "on" : "off");
            *why = msg;
            return false;
        }
        return true;
    }
    if (argc == 2 && !strcmp(sub, "drop")) {
        s_drop = (int)strtol(argv[1], NULL, 10);
        return true;
    }
    if (argc == 1 && !strcmp(sub, "garbage")) {
        static const uint8_t noise[] = {0x00, 0xAA, 0xFF, 0x13, 0xAA, 0x40, 0x00, 0x55};
        sim_link_feed(PDA_FEAT_KEYBOARD, noise, sizeof(noise));
        uint8_t f[KBD_FRAME_MAX];
        static const uint8_t q[KBD_REPORT_LEN] = {0, 0, 0x14}; /* "q", but its CRC is wrong */
        int n = kbd_frame(KBD_REPORT, 0, q, sizeof(q), f);
        f[n - 1] ^= 0x5A;
        sim_link_feed(PDA_FEAT_KEYBOARD, f, n);
        return true;
    }
    return false;
}
