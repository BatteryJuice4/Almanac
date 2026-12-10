/* test_hidkey.c — keyboard reports to events (os/hidkey.c). */

#include "os/evt.h"
#include "os/hidkey.h"
#include "test.h"

static void report(uint64_t t, uint8_t mods, uint8_t k1, uint8_t k2)
{
    uint8_t r[HIDKEY_REPORT_LEN] = {mods, 0, k1, k2};
    hidkey_report_at(r, sizeof(r), t);
}

/* Presses and releases one key; returns the character it typed, or -1. */
static int typed(uint8_t mods, uint8_t usage)
{
    evt_t e;
    report(0, mods, usage, 0);
    report(0, mods, 0, 0);
    if (!evt_poll(&e)) {
        return -1;
    }
    int ch = e.type == EVT_CHAR ? e.key.code : e.type == EVT_COMMAND ? 0x1000 + e.key.code : -2;
    while (evt_poll(&e)) {
    }
    return ch;
}

static int next_char(void)
{
    evt_t e;
    return evt_poll(&e) && e.type == EVT_CHAR ? e.key.code : -1;
}

int main(void)
{
    evt_init();
    hidkey_reset();

    /* Letters, Shift, digits and symbols. */
    CHECK_EQ(typed(0, 0x04), 'a');
    CHECK_EQ(typed(HIDKEY_MOD_LSHIFT, 0x04), 'A');
    CHECK_EQ(typed(HIDKEY_MOD_RSHIFT, 0x1D), 'Z');
    CHECK_EQ(typed(0, 0x1E), '1');
    CHECK_EQ(typed(0, 0x27), '0');
    CHECK_EQ(typed(HIDKEY_MOD_LSHIFT, 0x1F), '@');
    CHECK_EQ(typed(0, 0x2C), ' ');
    CHECK_EQ(typed(0, 0x38), '/');
    CHECK_EQ(typed(HIDKEY_MOD_LSHIFT, 0x38), '?');
    CHECK_EQ(typed(HIDKEY_MOD_LSHIFT, 0x34), '"');
    CHECK_EQ(typed(0, HIDKEY_USAGE_ENTER), '\n');
    CHECK_EQ(typed(0, HIDKEY_USAGE_BACKSPACE), '\b');
    CHECK_EQ(typed(0, 0x2B), EVT_CH_TAB); /* Tab moves the focus (revision 28) */
    CHECK_EQ(typed(HIDKEY_MOD_LSHIFT, 0x2B), EVT_CH_BACKTAB);
    CHECK_EQ(typed(HIDKEY_MOD_LCTRL, 0x2B), -1); /* Ctrl+Tab: nothing */
    CHECK_EQ(typed(0, 0x58), '\n'); /* keypad Enter */
    CHECK_EQ(typed(0, 0x59), '1');
    CHECK_EQ(typed(0, 0x63), '.');

    /* Caps Lock: letters only, and Shift undoes it. */
    CHECK_EQ(typed(0, HIDKEY_USAGE_CAPS_LOCK), -1);
    CHECK_EQ(typed(0, 0x05), 'B');
    CHECK_EQ(typed(HIDKEY_MOD_LSHIFT, 0x05), 'b');
    CHECK_EQ(typed(0, 0x1E), '1');
    CHECK_EQ(typed(0, HIDKEY_USAGE_CAPS_LOCK), -1);
    CHECK_EQ(typed(0, 0x05), 'b');

    /* Dead keys (docs/unicode.md stage 1c): AltGr with ' " ` ~ 6 ^ 0, then the letter. */
    const uint8_t ALTGR = HIDKEY_MOD_RALT, SHIFT = HIDKEY_MOD_LSHIFT;
    CHECK_EQ(typed(ALTGR, 0x34), -1);             /* AltGr+' types nothing yet */
    CHECK_EQ(typed(0, 0x08), 0xE9);               /* e: é */
    CHECK_EQ(typed(ALTGR | SHIFT, 0x34), -1);     /* AltGr+" */
    CHECK_EQ(typed(0, 0x18), 0xFC);               /* u: ü */
    CHECK_EQ(typed(ALTGR, 0x35), -1);             /* AltGr+` */
    CHECK_EQ(typed(SHIFT, 0x04), 0xC0);           /* A: À, the case kept */
    CHECK_EQ(typed(ALTGR, 0x23), -1);             /* AltGr+6 */
    CHECK_EQ(typed(0, 0x12), 0xF4);               /* o: ô */
    CHECK_EQ(typed(ALTGR | SHIFT, 0x35), -1);     /* AltGr+~ */
    CHECK_EQ(typed(0, 0x11), 0xF1);               /* n: ñ */
    CHECK_EQ(typed(ALTGR | SHIFT, 0x23), -1);     /* AltGr+^ */
    CHECK_EQ(typed(0, 0x06), 0x10D);              /* c: č */
    CHECK_EQ(typed(ALTGR, 0x27), -1);             /* AltGr+0 */
    CHECK_EQ(typed(0, 0x04), 0xE5);               /* a: å */
    CHECK_EQ(typed(ALTGR, 0x34), -1);
    CHECK_EQ(typed(0, 0x2C), 0xB4);               /* Space: the accent alone */
    CHECK_EQ(typed(ALTGR, 0x34), -1);
    report(0, 0, 0x1B, 0);                         /* x has no acute: ´ then x */
    report(0, 0, 0, 0);
    CHECK_EQ(next_char(), 0xB4);
    CHECK_EQ(next_char(), 'x');
    CHECK_EQ(next_char(), -1);
    CHECK_EQ(typed(0, 0x08), 'e');                /* and nothing is left waiting */
    CHECK_EQ(typed(ALTGR, 0x04), 0x1000 + 'A');   /* AltGr+a: a shortcut, as before */

    /* Shortcuts type nothing (they are command letters); Ctrl+Backspace still deletes. */
    CHECK_EQ(typed(HIDKEY_MOD_LCTRL, 0x06), 0x1000 + 'C');
    CHECK_EQ(typed(HIDKEY_MOD_RGUI, 0x06), 0x1000 + 'C');
    CHECK_EQ(typed(HIDKEY_MOD_LALT | HIDKEY_MOD_LSHIFT, 0x06), 0x1000 + 'C');
    CHECK_EQ(typed(HIDKEY_MOD_LCTRL, HIDKEY_USAGE_BACKSPACE), '\b');

    /* Arrows and Esc are buttons: key down, then key up on release. */
    evt_t e;
    report(0, 0, HIDKEY_USAGE_LEFT, 0);
    CHECK(evt_poll(&e) && e.type == EVT_KEY_DOWN && e.key.code == KEY_LEFT);
    report(0, 0, 0, 0);
    CHECK(evt_poll(&e) && e.type == EVT_KEY_UP && e.key.code == KEY_LEFT);
    report(0, 0, HIDKEY_USAGE_ESC, 0);
    CHECK(evt_poll(&e) && e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME);
    report(0, 0, 0, 0);
    CHECK(evt_poll(&e) && e.type == EVT_KEY_UP && e.key.code == KEY_HOME);
    report(0, 0, 0x3A, 0); /* F1 */
    CHECK(evt_poll(&e) && e.type == EVT_KEY_DOWN && e.key.code == KEY_APP1);
    report(0, 0, 0, 0);
    CHECK(evt_poll(&e) && e.type == EVT_KEY_UP);
    report(0, 0, 0x65, 0); /* Menu */
    CHECK(evt_poll(&e) && e.type == EVT_KEY_DOWN && e.key.code == KEY_MENU);
    report(0, 0, 0, 0);
    CHECK(evt_poll(&e) && e.type == EVT_KEY_UP);
    CHECK(!evt_poll(&e));

    /* Rolling over: a second key pressed while the first is held types once. */
    report(0, 0, 0x04, 0);
    report(0, 0, 0x04, 0x05);
    report(0, 0, 0x05, 0);
    report(0, 0, 0, 0);
    CHECK_EQ(next_char(), 'a');
    CHECK_EQ(next_char(), 'b');
    CHECK_EQ(next_char(), -1);

    /* Too many keys: the ErrorRollOver report changes nothing. */
    uint8_t roll[HIDKEY_REPORT_LEN] = {0, 0, 1, 1, 1, 1, 1, 1};
    hidkey_report_at(roll, sizeof(roll), 0);
    CHECK(!evt_poll(&e));
    /* Short reports are ignored. */
    hidkey_report_at(roll, 3, 0);
    CHECK(!evt_poll(&e));

    /* Repeat: the held key repeats after the delay, then at the rate; release stops it. */
    CHECK_EQ(hidkey_next_ms(1000), -1);
    report(1000, 0, 0x06, 0);
    CHECK_EQ(next_char(), 'c');
    CHECK_EQ(hidkey_next_ms(1000), HIDKEY_REPEAT_DELAY_MS);
    hidkey_tick(1000 + HIDKEY_REPEAT_DELAY_MS - 1);
    CHECK_EQ(next_char(), -1);
    hidkey_tick(1000 + HIDKEY_REPEAT_DELAY_MS);
    CHECK_EQ(next_char(), 'c');
    CHECK_EQ(hidkey_next_ms(1000 + HIDKEY_REPEAT_DELAY_MS), HIDKEY_REPEAT_MS);
    hidkey_tick(1000 + HIDKEY_REPEAT_DELAY_MS + HIDKEY_REPEAT_MS);
    CHECK_EQ(next_char(), 'c');
    /* A second key takes over the repeat; releasing the first leaves it running. */
    report(1600, 0, 0x06, 0x07);
    CHECK_EQ(next_char(), 'd');
    report(1610, 0, 0x07, 0);
    hidkey_tick(1600 + HIDKEY_REPEAT_DELAY_MS);
    CHECK_EQ(next_char(), 'd');
    report(2200, 0, 0, 0);
    CHECK_EQ(hidkey_next_ms(2200), -1);
    hidkey_tick(3000);
    CHECK_EQ(next_char(), -1);
    /* Enter and Esc never repeat; arrows do. */
    report(3000, 0, HIDKEY_USAGE_ENTER, 0);
    CHECK_EQ(hidkey_next_ms(3000), -1);
    report(3000, 0, 0, 0);
    report(3000, 0, HIDKEY_USAGE_DOWN, 0);
    CHECK_EQ(hidkey_next_ms(3000), HIDKEY_REPEAT_DELAY_MS);
    while (evt_poll(&e)) {
    }
    hidkey_tick(3000 + HIDKEY_REPEAT_DELAY_MS);
    CHECK(evt_poll(&e) && e.type == EVT_KEY_DOWN && e.key.code == KEY_DOWN);
    /* The keyboard went away while a key was down: the repeat stops. */
    hidkey_reset();
    CHECK_EQ(hidkey_next_ms(4000), -1);

    /* The reverse table, used by the simulator. */
    bool shift;
    CHECK_EQ(hidkey_usage_for('a', &shift), 0x04);
    CHECK(!shift);
    CHECK_EQ(hidkey_usage_for('Q', &shift), 0x14);
    CHECK(shift);
    CHECK_EQ(hidkey_usage_for('\n', &shift), HIDKEY_USAGE_ENTER);
    CHECK_EQ(hidkey_usage_for('~', &shift), 0x35);
    CHECK(shift);
    CHECK_EQ(hidkey_usage_for(0xE9, &shift), 0);
    /* Every printable ASCII character has a key, and typing it gives it back. */
    for (unsigned ch = ' '; ch < 0x7F; ch++) {
        uint8_t u = hidkey_usage_for(ch, &shift);
        CHECK(u != 0);
        CHECK_EQ(typed(shift ? HIDKEY_MOD_LSHIFT : 0, u), (int)ch);
    }

    TEST_MAIN_END();
}
