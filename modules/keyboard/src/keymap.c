/*
 * keymap.c — the keyboard sled's keys (keymap.h).
 */
#include "keymap.h"

#include <stddef.h>

#define S(u) {(u), true}
#define P(u) {(u), false}
#define NONE {0, false}

/* HID usages (Keyboard/Keypad page 0x07) */
#define U_ENTER  0x28
#define U_HOME   0x29 /* Esc: the launcher */
#define U_DEL    0x2A /* Backspace */
#define U_SPACE  0x2C
#define U_CAPS   0x39
#define U_RIGHT  0x4F
#define U_LEFT   0x50
#define U_DOWN   0x51
#define U_UP     0x52
#define U_PGUP   0x4B
#define U_PGDN   0x4E
#define U_MENU   0x65 /* Application */
#define U_LSHIFT 0xE1 /* a modifier: the sled turns it into the report's Shift bit */

/* One row of keys per line. */
/* clang-format off */
static const keymap_key_t s_base[KEYMAP_KEYS] = {
    /* q w e r t y u i o p */
    P(0x14), P(0x1A), P(0x08), P(0x15), P(0x17), P(0x1C), P(0x18), P(0x0C), P(0x12), P(0x13),
    /* a s d f g h j k l Del */
    P(0x04), P(0x16), P(0x07), P(0x09), P(0x0A), P(0x0B), P(0x0D), P(0x0E), P(0x0F), P(U_DEL),
    /* Shift z x c v b n m , Enter */
    P(U_LSHIFT), P(0x1D), P(0x1B), P(0x06), P(0x19), P(0x05), P(0x11), P(0x10), P(0x36), P(U_ENTER),
    /* Fn Home Menu Space . Left Up Down Right (spare) */
    NONE, P(U_HOME), P(U_MENU), P(U_SPACE), P(0x37), P(U_LEFT), P(U_UP), P(U_DOWN), P(U_RIGHT), NONE,
};

static const keymap_key_t s_fn[KEYMAP_KEYS] = {
    /* 1 2 3 4 5 6 7 8 9 0 */
    P(0x1E), P(0x1F), P(0x20), P(0x21), P(0x22), P(0x23), P(0x24), P(0x25), P(0x26), P(0x27),
    /* @ # $ % & * - + = Del */
    S(0x1F), S(0x20), S(0x21), S(0x22), S(0x24), S(0x25), P(0x2D), S(0x2E), P(0x2E), P(U_DEL),
    /* Caps ( ) : ; " ' / ? Enter */
    P(U_CAPS), S(0x26), S(0x27), S(0x33), P(0x33), S(0x34), P(0x34), P(0x38), S(0x38), P(U_ENTER),
    /* Fn Home Menu Space ! Left PgUp PgDn Right (spare) */
    NONE, P(U_HOME), P(U_MENU), P(U_SPACE), S(0x1E), P(U_LEFT), P(U_PGUP), P(U_PGDN), P(U_RIGHT), NONE,
};
/* clang-format on */

static const char *const s_names[KEYMAP_KEYS] = {
    "q",     "w",    "e",    "r",     "t", "y",    "u",  "i",    "o",     "p",
    "a",     "s",    "d",    "f",     "g", "h",    "j",  "k",    "l",     "Del",
    "Shift", "z",    "x",    "c",     "v", "b",    "n",  "m",    ",",     "Enter",
    "Fn",    "Home", "Menu", "Space", ".", "Left", "Up", "Down", "Right", "",
};

/* What each key types, for keymap_for_char: base layer, then Fn ('\0': nothing). */
static const char s_base_ch[] = "qwertyuiopasdfghjkl\b\0zxcvbnm,\n\0\0\0 .\0\0\0\0";
static const char s_fn_ch[] = "1234567890@#$%&*-+=\b\0():;\"'/?\n\0\0\0 !\0\0\0\0";

keymap_key_t keymap_get(int k, bool fn)
{
    keymap_key_t none = NONE;
    if (k < 0 || k >= KEYMAP_KEYS) {
        return none;
    }
    return fn ? s_fn[k] : s_base[k];
}

const char *keymap_name(int k)
{
    return k >= 0 && k < KEYMAP_KEYS ? s_names[k] : "";
}

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

int keymap_find(const char *name)
{
    if (!name || !name[0]) {
        return -1;
    }
    for (int k = 0; k < KEYMAP_USED; k++) {
        const char *a = s_names[k], *b = name;
        while (*a && *b && lower((unsigned char)*a) == lower((unsigned char)*b)) {
            a++;
            b++;
        }
        if (!*a && !*b) {
            return k;
        }
    }
    return -1;
}

int keymap_for_char(unsigned ch, bool *fn, bool *shift)
{
    *fn = *shift = false;
    if (ch == 0) {
        return -1;
    }
    for (int k = 0; k < KEYMAP_USED; k++) {
        if ((unsigned char)s_base_ch[k] == ch) {
            return k;
        }
    }
    if (ch >= 'A' && ch <= 'Z') {
        *shift = true;
        return keymap_for_char(ch - 'A' + 'a', fn, &(bool){false});
    }
    for (int k = 0; k < KEYMAP_USED; k++) {
        if ((unsigned char)s_fn_ch[k] == ch) {
            *fn = true;
            return k;
        }
    }
    return -1;
}
