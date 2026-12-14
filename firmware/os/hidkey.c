#include "os/hidkey.h"

#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "ui/accent.h"

#define KEYS 6 /* key slots in a boot report */

/* Characters for usages 0x04..0x38 (a..z, 1..0, Enter .. '/'), unshifted and shifted.
 * 0 = not a character. */
#define FIRST_CHAR 0x04
static const char s_plain[] = "abcdefghijklmnopqrstuvwxyz1234567890\n\0\b\0 -=[]\\\0;'`,./";
static const char s_shift[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\0\b\0 _+{}|\0:\"~<>?";
#define LAST_CHAR (FIRST_CHAR + (int)sizeof(s_plain) - 2)

/* Keypad 0x54..0x63: / * - + Enter 1..9 0 . */
#define FIRST_PAD 0x54
static const char s_pad[] = "/*-+\n1234567890.";
#define LAST_PAD (FIRST_PAD + (int)sizeof(s_pad) - 2)

typedef struct {
    uint8_t type; /* EVT_CHAR or EVT_KEY_DOWN, or ACT_DEAD (code: a ui_accent_t); 0 = nothing */
    uint16_t code;
    bool repeats;
} action_t;

#define ACT_DEAD 0xFF

/* Dead keys: Right Alt (AltGr) with a key adds an accent to the next letter. */
static const struct {
    char ch; /* the key's character, Shift applied */
    uint8_t accent;
    uint16_t alone; /* typed when the next key is Space, or no such letter */
} k_dead[] = {
    {'\'', UI_ACC_ACUTE, 0xB4},     {'"', UI_ACC_DIAERESIS, 0xA8}, {'`', UI_ACC_GRAVE, '`'},
    {'~', UI_ACC_TILDE, '~'},        {'6', UI_ACC_CIRCUMFLEX, '^'}, {'^', UI_ACC_CARON, 0x2C7},
    {'0', UI_ACC_RING, 0xB0},
};

static struct {
    uint8_t held[KEYS]; /* usages in the last report */
    uint8_t mods;
    bool caps;
    action_t rep; /* the key that repeats, if rep.type */
    uint8_t dead; /* a dead key's accent waiting for the next letter (0: none) */
    uint8_t rep_usage;
    uint64_t rep_at;   /* when the next repeat is due */
    uint64_t last_at;  /* the last report */
    uint32_t stale_ms; /* hidkey_report_resent(): let go after this long; 0 = never */
} s;

static action_t action_for(uint8_t usage, uint8_t mods, bool caps)
{
    action_t a = {0, 0, false};
    bool shift = (mods & (HIDKEY_MOD_LSHIFT | HIDKEY_MOD_RSHIFT)) != 0;
    bool cmd = (mods & (HIDKEY_MOD_LCTRL | HIDKEY_MOD_RCTRL | HIDKEY_MOD_LALT | HIDKEY_MOD_RALT |
                        HIDKEY_MOD_LGUI | HIDKEY_MOD_RGUI)) != 0;
    char ch = 0;
    if (usage == HIDKEY_USAGE_TAB) { /* moves the focus in forms (Shift: back) */
        if (cmd) {
            return a;
        }
        a.type = EVT_CHAR;
        a.code = shift ? EVT_CH_BACKTAB : EVT_CH_TAB;
        return a;
    }
    if (usage >= FIRST_CHAR && usage <= LAST_CHAR) {
        int i = usage - FIRST_CHAR;
        bool letter = usage <= 0x1D;
        ch = (shift != (letter && caps)) ? s_shift[i] : s_plain[i];
    } else if (usage >= FIRST_PAD && usage <= LAST_PAD) {
        ch = s_pad[usage - FIRST_PAD];
    }
    if (ch && (mods & HIDKEY_MOD_RALT) && !(mods & (HIDKEY_MOD_LCTRL | HIDKEY_MOD_RCTRL))) {
        for (unsigned i = 0; i < sizeof(k_dead) / sizeof(k_dead[0]); i++) {
            if (k_dead[i].ch == ch) { /* AltGr + ' ` ^ ~ " ...: a dead key */
                a.type = ACT_DEAD;
                a.code = k_dead[i].accent;
                return a;
            }
        }
    }
    if (ch) {
        if (cmd && ch != '\n' && ch != '\b') { /* a shortcut, not typing */
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                ch == ' ') { /* Ctrl+Space: ui_form_command */
                a.type = EVT_COMMAND;
                a.code = (uint16_t)(ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch);
                if (usage == 0x1D) { /* as on PCs: Ctrl+Z undoes (U), Ctrl+Shift+Z redoes (Z) */
                    a.code = shift ? 'Z' : 'U';
                }
            }
            return a;
        }
        a.type = EVT_CHAR;
        a.code = (uint16_t)(unsigned char)ch;
        a.repeats = ch != '\n';
        return a;
    }
    static const struct {
        uint8_t usage;
        uint8_t key;
        bool repeats;
    } keys[] = {
        {HIDKEY_USAGE_RIGHT, KEY_RIGHT, true},
        {HIDKEY_USAGE_LEFT, KEY_LEFT, true},
        {HIDKEY_USAGE_DOWN, KEY_DOWN, true},
        {HIDKEY_USAGE_UP, KEY_UP, true},
        {0x4B, KEY_UP, true},   /* Page Up */
        {0x4E, KEY_DOWN, true}, /* Page Down */
        {HIDKEY_USAGE_ESC, KEY_HOME, false},
        {0x65, KEY_MENU, false}, /* Application */
        {0x3E, KEY_MENU, false}, /* F5 */
        {0x3A, KEY_APP1, false},
        {0x3B, KEY_APP2, false},
        {0x3C, KEY_APP3, false},
        {0x3D, KEY_APP4, false},
    };
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        if (keys[i].usage == usage) {
            a.type = EVT_KEY_DOWN;
            a.code = keys[i].key;
            a.repeats = keys[i].repeats;
        }
    }
    return a;
}

static uint16_t dead_alone(uint8_t accent)
{
    for (unsigned i = 0; i < sizeof(k_dead) / sizeof(k_dead[0]); i++) {
        if (k_dead[i].accent == accent) {
            return k_dead[i].alone;
        }
    }
    return 0;
}

static void post(const action_t *a)
{
    if (a->type == ACT_DEAD) {
        s.dead = (uint8_t)a->code; /* the next letter gets it */
        return;
    }
    if (a->type == EVT_CHAR && s.dead) {
        uint8_t acc = s.dead;
        s.dead = 0;
        uint32_t with = a->code < 0x80 ? ui_accent_add(a->code, (ui_accent_t)acc) : 0;
        if (with) {
            evt_post_char(with); /* AltGr+' then e: é */
            return;
        }
        evt_post_char(dead_alone(acc)); /* the accent by itself, then what was typed */
        if (a->code == ' ') {
            return;
        }
    } else if (a->type == EVT_KEY_DOWN) {
        s.dead = 0;
    }
    if (a->type == EVT_CHAR) {
        evt_post_char(a->code);
    } else if (a->type) {
        evt_post_key((evt_type_t)a->type, (evt_key_t)a->code);
    }
}

void hidkey_reset(void)
{
    uint32_t st = hal_critical_enter();
    memset(&s, 0, sizeof(s));
    hal_critical_exit(st);
}

static void report(const uint8_t *r, int len, uint64_t now, uint32_t stale_ms)
{
    if (!r || len < HIDKEY_REPORT_LEN) {
        return;
    }
    uint32_t cs = hal_critical_enter();
    s.last_at = now;
    s.stale_ms = stale_ms;
    hal_critical_exit(cs);
    if (r[2] == 0x01) {
        return; /* ErrorRollOver: too many keys down; the report says nothing useful */
    }
    action_t down[KEYS];
    evt_key_t up[KEYS];
    int nd = 0, nu = 0;

    uint32_t st = hal_critical_enter();
    uint8_t mods = r[0];
    /* Released keys: key-up for the buttons, and the repeat stops. */
    for (int i = 0; i < KEYS; i++) {
        uint8_t u = s.held[i];
        if (!u || memchr(r + 2, u, KEYS)) {
            continue;
        }
        action_t a = action_for(u, s.mods, s.caps);
        if (a.type == EVT_KEY_DOWN) {
            up[nu++] = (evt_key_t)a.code;
        }
        if (u == s.rep_usage) {
            s.rep.type = 0;
            s.rep_usage = 0;
        }
    }
    /* Newly pressed keys, in report order. */
    for (int i = 0; i < KEYS; i++) {
        uint8_t u = r[2 + i];
        if (!u || memchr(s.held, u, KEYS)) {
            continue;
        }
        if (u == HIDKEY_USAGE_CAPS_LOCK) {
            s.caps = !s.caps;
            continue;
        }
        action_t a = action_for(u, mods, s.caps);
        if (!a.type) {
            continue;
        }
        down[nd++] = a;
        if (a.repeats && a.type != ACT_DEAD) {
            s.rep = a;
            s.rep_usage = u;
            s.rep_at = now + HIDKEY_REPEAT_DELAY_MS;
        } else {
            s.rep.type = 0;
            s.rep_usage = 0;
        }
    }
    memcpy(s.held, r + 2, KEYS);
    s.mods = mods;
    hal_critical_exit(st);

    for (int i = 0; i < nu; i++) {
        evt_post_key(EVT_KEY_UP, up[i]);
    }
    for (int i = 0; i < nd; i++) {
        post(&down[i]);
    }
}

void hidkey_report_at(const uint8_t *r, int len, uint64_t now)
{
    report(r, len, now, 0);
}

void hidkey_report_resent(const uint8_t *r, int len, uint64_t now, uint32_t stale_ms)
{
    report(r, len, now, stale_ms);
}

bool hidkey_caps(void)
{
    return s.caps;
}

static bool any_held(void)
{
    for (int i = 0; i < KEYS; i++) {
        if (s.held[i]) {
            return true;
        }
    }
    return false;
}

void hidkey_report(const uint8_t *r, int len)
{
    hidkey_report_at(r, len, hal_time_ms());
}

int32_t hidkey_next_ms(uint64_t now)
{
    uint32_t st = hal_critical_enter();
    int32_t ms = -1;
    if (s.rep.type) {
        ms = s.rep_at <= now ? 0 : (int32_t)(s.rep_at - now);
    }
    if (s.stale_ms && any_held()) {
        uint64_t due = s.last_at + s.stale_ms;
        int32_t left = due <= now ? 0 : (int32_t)(due - now);
        if (ms < 0 || left < ms) {
            ms = left;
        }
    }
    hal_critical_exit(st);
    return ms;
}

void hidkey_tick(uint64_t now)
{
    action_t a = {0, 0, false};
    uint32_t st = hal_critical_enter();
    bool stale = s.stale_ms && any_held() && now >= s.last_at + s.stale_ms;
    hal_critical_exit(st);
    if (stale) { /* the sender went quiet with keys held: let them go */
        static const uint8_t none[HIDKEY_REPORT_LEN];
        report(none, HIDKEY_REPORT_LEN, now, 0);
        return;
    }
    st = hal_critical_enter();
    if (s.rep.type && now >= s.rep_at) {
        a = s.rep;
        s.rep_at = now + HIDKEY_REPEAT_MS; /* a slow UI drops repeats instead of queuing them */
    }
    hal_critical_exit(st);
    if (a.type && evt_pending() < EVT_QUEUE_LEN / 2) {
        post(&a);
    }
}

uint8_t hidkey_usage_for(unsigned ch, bool *shift)
{
    *shift = false;
    if (ch == 0) {
        return 0;
    }
    for (int i = 0; i <= LAST_CHAR - FIRST_CHAR; i++) {
        if ((unsigned char)s_plain[i] == ch) {
            return (uint8_t)(FIRST_CHAR + i);
        }
        if ((unsigned char)s_shift[i] == ch) {
            *shift = true;
            return (uint8_t)(FIRST_CHAR + i);
        }
    }
    return 0;
}
