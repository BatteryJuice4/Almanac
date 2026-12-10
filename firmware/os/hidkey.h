/*
 * hidkey.h — typing on a Bluetooth keyboard.
 *
 * The HAL hands over the keyboard's boot-protocol input reports (8 bytes: modifier bits,
 * a reserved byte, then up to 6 pressed keys as usages from the Keyboard/Keypad page 0x07
 * of the USB HID Usage Tables) and this module turns them into the OS's events, US layout:
 *
 *   letters, digits, symbols, space, keypad   EVT_CHAR (Shift and Caps Lock apply)
 *   Enter, keypad Enter / Backspace           EVT_CHAR '\n' / '\b'
 *   Tab / Shift+Tab                           EVT_CHAR EVT_CH_TAB / EVT_CH_BACKTAB
 *   arrows, Page Up / Page Down               EVT_KEY_DOWN/UP KEY_LEFT ... (Page = Up/Down)
 *   Esc                                       KEY_HOME (the launcher)
 *   Menu key (Application), F5                KEY_MENU
 *   F1 .. F4                                  KEY_APP1 .. KEY_APP4
 *
 * With Ctrl, Alt or the Windows/Command key held, characters are not typed: letters and
 * digits come as EVT_COMMAND (menu shortcuts), except Ctrl+Z = 'U' (Undo) and
 * Ctrl+Shift+Z = 'Z' (Redo), as on PCs. Dead keys (stage 1c, docs/unicode.md): Right Alt
 * (AltGr) with ' " ` ~ 6 ^ 0 adds an acute, diaeresis, grave, tilde, circumflex, caron or
 * ring to the next letter (AltGr+' then e: é); another key types the accent by itself and
 * then that key, Space the accent alone. The last key pressed repeats while held: after HIDKEY_REPEAT_DELAY_MS,
 * every HIDKEY_REPEAT_MS (characters, Backspace and arrows only).
 *
 * hidkey_report() may be called from any task (the radio task on the device); repeats
 * are posted by hidkey_tick(), which the OS loop calls (os.c), sleeping until
 * hidkey_next_ms() says the next one is due. No allocation.
 */
#ifndef PDA_OS_HIDKEY_H
#define PDA_OS_HIDKEY_H

#include <stdbool.h>
#include <stdint.h>

#define HIDKEY_REPORT_LEN      8
#define HIDKEY_REPEAT_DELAY_MS 500
#define HIDKEY_REPEAT_MS       70

/* Modifier bits (first byte of a report) */
#define HIDKEY_MOD_LCTRL  0x01
#define HIDKEY_MOD_LSHIFT 0x02
#define HIDKEY_MOD_LALT   0x04
#define HIDKEY_MOD_LGUI   0x08
#define HIDKEY_MOD_RCTRL  0x10
#define HIDKEY_MOD_RSHIFT 0x20
#define HIDKEY_MOD_RALT   0x40
#define HIDKEY_MOD_RGUI   0x80

/* A few usages, for the simulator and tests */
#define HIDKEY_USAGE_ENTER     0x28
#define HIDKEY_USAGE_ESC       0x29
#define HIDKEY_USAGE_TAB       0x2B
#define HIDKEY_USAGE_BACKSPACE 0x2A
#define HIDKEY_USAGE_CAPS_LOCK 0x39
#define HIDKEY_USAGE_RIGHT     0x4F
#define HIDKEY_USAGE_LEFT      0x50
#define HIDKEY_USAGE_DOWN      0x51
#define HIDKEY_USAGE_UP        0x52

/* The keyboard connected or went away: nothing is held, Caps Lock is off. */
void hidkey_reset(void);

/* One input report (shorter ones are ignored). Uses hal_time_ms() for repeats. */
void hidkey_report(const uint8_t *report, int len);
void hidkey_report_at(const uint8_t *report, int len, uint64_t now_ms);

/* A report from a sender that sends it again while keys are held (the keyboard sled,
 * os/kbd.c): if no report comes for stale_ms while keys are held, they are let go, so a
 * lost release cannot leave a key repeating. */
void hidkey_report_resent(const uint8_t *report, int len, uint64_t now_ms, uint32_t stale_ms);

/* Caps Lock is on. */
bool hidkey_caps(void);

/* Milliseconds from now_ms until a repeat is due (0 = now), or -1 if no key repeats (or a resending
 * sender's keys are to be let go: hidkey_report_resent). */
int32_t hidkey_next_ms(uint64_t now_ms);
/* Posts the repeat that is due, if any. */
void hidkey_tick(uint64_t now_ms);

/* The usage that types `ch` on a US keyboard, and whether it needs Shift; 0 if none.
 * '\n' = Enter, '\b' = Backspace. */
uint8_t hidkey_usage_for(unsigned ch, bool *shift);

#endif /* PDA_OS_HIDKEY_H */
