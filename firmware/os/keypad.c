/* keypad.c — a phone's keys (keypad.h). */
#include "os/keypad.h"

#include <string.h>

#include "hal.h"
#include "os/sounds.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/utf8.h"

/* ---- Letters ----------------------------------------------------------------------------- */

/* A key's characters in the order its taps give them: the letters printed on it, its digit,
 * then accented letters. */
static const char *const k_letters[10] = {
    " 0",
    ".,?!'1-@/:_\"()",
    "abc2\xc3\xa0\xc3\xa1\xc3\xa2\xc3\xa4\xc3\xa3\xc3\xa5\xc3\xa6\xc3\xa7", /* à á â ä ã å æ ç */
    "def3\xc3\xa8\xc3\xa9\xc3\xaa\xc3\xab",                                 /* è é ê ë */
    "ghi4\xc3\xac\xc3\xad\xc3\xae\xc3\xaf",                                 /* ì í î ï */
    "jkl5",
    "mno6\xc3\xb1\xc3\xb2\xc3\xb3\xc3\xb4\xc3\xb6\xc3\xb5\xc3\xb8", /* ñ ò ó ô ö õ ø */
    "pqrs7\xc3\x9f",                                                 /* ß */
    "tuv8\xc3\xb9\xc3\xba\xc3\xbb\xc3\xbc",                         /* ù ú û ü */
    "wxyz9\xc3\xbd\xc3\xbf",                                         /* ý ÿ */
};

typedef enum { M_LOWER = 0, M_ONCE, M_CAPS, M_DIGITS, M_COUNT } letters_t;
static letters_t s_mode;
static bool s_chosen;  /* # was pressed here: no capital of its own accord */
static bool s_letters; /* keypad_want_letters() */
static bool s_typing;  /* keypad_want_typing() */

static int s_tap_key = -1; /* the digit key being tapped through, or -1 */
static int s_tap_i;
static bool s_tap_upper;
static uint64_t s_tap_until;

/* ---- Held keys --------------------------------------------------------------------------- */

static uint16_t s_held; /* the key down that does something more when held (0: none) */
static uint64_t s_held_at;
static bool s_held_done;  /* it has */
static uint16_t s_rep;    /* the key repeating: an arrow or Back */
static uint64_t s_rep_at;

static bool s_ptr;
static bool s_show; /* the screen changed with no event to tell of it */
static int s_px, s_py, s_run; /* the pointer, and how many steps it ran without a stop */
static bool s_pen;            /* OK is down: the pointer is a pen on the screen */

static void put(evt_type_t type, uint16_t code)
{
    evt_t e = {.type = (uint16_t)type, .pad = EVT_COOKED, .time_ms = (uint32_t)hal_time_ms()};
    e.key.code = code;
    evt_post(&e);
}

static void put_key(uint16_t code)
{
    put(EVT_KEY_DOWN, code);
    put(EVT_KEY_UP, code);
}

void keypad_reset(void)
{
    s_mode = M_LOWER;
    s_chosen = s_letters = s_held_done = s_pen = false;
    s_tap_key = -1;
    s_held = s_rep = 0;
    keypad_set_pointer(false);
}

void keypad_want_letters(bool on)
{
    s_letters = on;
    s_tap_key = -1;
}

void keypad_want_typing(bool on)
{
    s_typing = on;
    if (on) {
        s_letters = true;
    }
}

static bool can_rub_out(void)
{
    return ui_form_can_rub_out() || (s_typing && !ui_modal_open());
}

/* What digits do now. */
static ui_text_focus_t focus(void)
{
    ui_text_focus_t t = ui_form_text_focus();
    return t == UI_TEXT_NONE && s_letters && !ui_modal_open() ? UI_TEXT_WORDS : t;
}

static letters_t mode_now(ui_text_focus_t t)
{
    if (!s_chosen && s_mode == M_LOWER && t == UI_TEXT_SENTENCES && ui_form_at_sentence()) {
        return M_ONCE;
    }
    if (t == UI_TEXT_TEL && !s_chosen && s_mode == M_LOWER) {
        return M_DIGITS;
    }
    return s_mode;
}

bool keypad_tapping(void)
{
    return s_tap_key >= 0;
}

const char *keypad_mode_label(void)
{
    static const char *const k[M_COUNT] = {"abc", "Abc", "ABC", "123"};
    ui_text_focus_t t = focus();
    if (t == UI_TEXT_NONE || (t == UI_TEXT_WORDS && s_letters && !s_typing && !ui_form_text_focus())) {
        return "";
    }
    if (s_tap_key >= 0 && t != UI_TEXT_NUMBER) {
        return s_mode == M_CAPS ? k[M_CAPS] : s_tap_upper ? k[M_ONCE] : k[M_LOWER];
    }
    return t == UI_TEXT_NUMBER ? k[M_DIGITS] : k[mode_now(t)];
}

/* The i-th character of a key, round. */
static uint32_t letter(int key, int i)
{
    const char *s = k_letters[key], *p = s;
    for (; i > 0; i--) {
        p += utf8_next(p, 0, (int)strlen(p));
        if (!*p) {
            p = s;
        }
    }
    return utf8_decode(p, -1, NULL);
}

static void type(uint32_t c, bool upper)
{
    put(EVT_CHAR, (uint16_t)(upper ? utf8_upper(c) : c));
}

static void digit(int d, uint64_t now)
{
    ui_text_focus_t t = focus();
    letters_t m = mode_now(t);
    if (t == UI_TEXT_NONE || t == UI_TEXT_NUMBER || m == M_DIGITS) {
        put(EVT_CHAR, (uint16_t)('0' + d));
        return;
    }
    if (s_tap_key == d && now < s_tap_until) {
        put(EVT_CHAR, '\b');
        type(letter(d, ++s_tap_i), s_tap_upper);
    } else {
        s_tap_key = d;
        s_tap_i = 0;
        s_tap_upper = m == M_ONCE || m == M_CAPS;
        if (m == M_ONCE) {
            s_mode = M_LOWER;
        }
        if (t != UI_TEXT_TEL) {
            s_chosen = false;
        }
        type(letter(d, 0), s_tap_upper);
    }
    s_tap_until = now + KEYPAD_TAP_MS;
}

/* ---- The pointer ------------------------------------------------------------------------- */

bool keypad_pointer(void)
{
    return s_ptr;
}

void keypad_set_pointer(bool on)
{
    if (on && !s_ptr && s_px == 0) { /* where it was last, or the middle */
        s_px = ui_app_width() / 2;
        s_py = ui_app_height() / 2;
    }
    s_ptr = on;
    if (s_pen) {
        s_pen = false;
        evt_post_pen(EVT_PEN_UP, s_px, s_py);
    }
    ui_fb_set_pointer(on ? s_px : -1, on ? s_py : 0);
    s_show = true;
}

static void pointer_move(uint16_t key)
{
    s_run++;
    int d = s_run < 4 ? 2 : s_run < 12 ? 5 : 9; /* slow first, then faster */
    s_px += key == KEY_LEFT ? -d : key == KEY_RIGHT ? d : 0;
    s_py += key == KEY_UP ? -d : key == KEY_DOWN ? d : 0;
    int w = ui_app_width() - 1, h = ui_app_height() - 1;
    s_px = s_px < 0 ? 0 : s_px > w ? w : s_px;
    s_py = s_py < 0 ? 0 : s_py > h ? h : s_py;
    ui_fb_set_pointer(s_px, s_py);
    s_show = true;
    if (s_pen) {
        evt_post_pen(EVT_PEN_MOVE, s_px, s_py);
    }
}

/* ---- Keys -------------------------------------------------------------------------------- */

static bool is_arrow(uint16_t k)
{
    return k >= KEY_UP && k <= KEY_RIGHT;
}

static void hold(uint16_t k, uint64_t now, uint32_t ms)
{
    s_held = k;
    s_held_at = now + ms;
    s_held_done = false;
}

/* One press of a key that repeats. */
static void press_again(uint16_t k)
{
    if (is_arrow(k) && s_ptr) {
        pointer_move(k);
    } else if (is_arrow(k)) {
        put(EVT_KEY_DOWN, k);
    } else {
        put(EVT_CHAR, '\b');
    }
}

static void repeat(uint16_t k, uint64_t now)
{
    s_rep = k;
    s_rep_at = now + (s_ptr && is_arrow(k) ? 120 : KEYPAD_REPEAT_DELAY_MS);
}

static bool down(uint16_t k)
{
    uint64_t now = hal_time_ms();
    if (k < KEY_0 || k > KEY_9 || s_tap_key != k - KEY_0) {
        s_tap_key = -1;
    }
    snd_key();
    if (k >= KEY_0 && k <= KEY_9) {
        digit(k - KEY_0, now);
        hold(k, now, KEYPAD_HOLD_MS);
        return true;
    }
    switch (k) {
    case KEY_UP:
    case KEY_DOWN:
    case KEY_LEFT:
    case KEY_RIGHT:
        s_run = 0;
        repeat(k, now);
        press_again(k);
        return true;
    case KEY_OK:
        if (s_ptr) {
            s_pen = true;
            evt_post_pen(EVT_PEN_DOWN, s_px, s_py);
        } else {
            hold(k, now, KEYPAD_HOLD_MS);
        }
        return true;
    case KEY_SOFT1:
        hold(k, now, KEYPAD_HOLD_MS);
        return true;
    case KEY_BACK:
        if (can_rub_out()) {
            put(EVT_CHAR, '\b');
            repeat(k, now);
            return true;
        }
        put_key(KEY_BACK);
        return true;
    case KEY_SOFT2:
        put_key(KEY_BACK);
        return true;
    case KEY_END:
        hold(k, now, KEYPAD_END_HOLD_MS);
        return true;
    case KEY_STAR:
        hold(k, now, KEYPAD_HOLD_MS);
        return true;
    case KEY_HASH: {
        ui_text_focus_t t = focus();
        if (t == UI_TEXT_NONE || t == UI_TEXT_NUMBER) {
            put(EVT_CHAR, t == UI_TEXT_NUMBER ? '-' : '#');
        } else {
            s_mode = (letters_t)((mode_now(t) + 1) % M_COUNT);
            s_chosen = true;
            s_show = true;
        }
        return true;
    }
    default:
        return false; /* Call, volume, shortcuts, the lid */
    }
}

static void up(uint16_t k)
{
    if (k == s_rep) {
        s_rep = 0;
        if (is_arrow(k) && !s_ptr) {
            put(EVT_KEY_UP, k);
        }
    }
    if (k == KEY_OK && s_pen) {
        s_pen = false;
        evt_post_pen(EVT_PEN_UP, s_px, s_py);
    }
    if (k != s_held) {
        return;
    }
    s_held = 0;
    if (s_held_done) {
        return;
    }
    switch (k) { /* pressed, not held */
    case KEY_OK:
        put(EVT_CHAR, '\n');
        break;
    case KEY_SOFT1:
        put_key(KEY_SOFT1);
        break;
    case KEY_END:
        keypad_set_pointer(false);
        put_key(KEY_HOME);
        break;
    case KEY_STAR: {
        ui_text_focus_t t = focus();
        if (t == UI_TEXT_NONE || t == UI_TEXT_NUMBER) {
            put(EVT_CHAR, t == UI_TEXT_NUMBER ? '.' : '*');
        } else {
            put_key(KEY_STAR); /* the symbols */
        }
        break;
    }
    default:
        break;
    }
}

bool keypad_take(const evt_t *e)
{
    if ((e->type != EVT_KEY_DOWN && e->type != EVT_KEY_UP) || e->pad == EVT_COOKED ||
        hal_keypad() != HAL_KEYPAD_PHONE) {
        return false;
    }
    uint16_t k = e->key.code;
    if (k >= KEY_HW_COUNT || k == KEY_POWER) {
        return false; /* a Bluetooth keyboard's */
    }
    if (hal_lid_closed()) {
        return false; /* only the side keys can be reached */
    }
    if (e->type == EVT_KEY_DOWN) {
        return down(k);
    }
    up(k);
    return (k >= KEY_SOFT1 && k <= KEY_HASH && k != KEY_CALL && k != KEY_VOL_UP && k != KEY_VOL_DOWN) ||
           is_arrow(k);
}

void keypad_tick(uint64_t now)
{
    if (s_tap_key >= 0 && now >= s_tap_until) {
        s_tap_key = -1;
        s_show = true;
        if (focus() == UI_TEXT_TEL) { /* the password's last letter is a star now */
            ui_form_text_redraw();
            put(EVT_NIL, 0);
        }
    }
    if (s_rep && now >= s_rep_at) {
        if (s_rep == KEY_BACK && !can_rub_out()) {
            s_rep = 0; /* all gone: holding it longer doesn't leave the screen */
        } else {
            s_rep_at = now + (s_ptr && is_arrow(s_rep) ? 30 : KEYPAD_REPEAT_MS);
            press_again(s_rep);
        }
    }
    if (!s_held || s_held_done || now < s_held_at) {
        return;
    }
    s_held_done = true;
    if (s_held == KEY_OK) {
        put_key(KEY_OK);
    } else if (s_held == KEY_SOFT1) {
        put_key(KEY_MENU);
    } else if (s_held == KEY_END) {
        put_key(KEY_POWER);
    } else if (s_held == KEY_STAR) {
        keypad_set_pointer(!s_ptr);
    } else if (s_tap_key >= 0 && letter(s_tap_key, s_tap_i) != (uint32_t)('0' + s_tap_key)) {
        put(EVT_CHAR, '\b'); /* a digit held: the digit instead of its letter */
        put(EVT_CHAR, (uint16_t)('0' + s_tap_key));
        s_tap_key = -1;
    }
}

int32_t keypad_next_ms(uint64_t now)
{
    if (s_show) { /* the pointer, how letters are typed: no app draws them */
        s_show = false;
        ui_fb_flush();
    }
    uint64_t at = 0;
    if (s_rep) {
        at = s_rep_at;
    }
    if (s_held && !s_held_done && (!at || s_held_at < at)) {
        at = s_held_at;
    }
    if (s_tap_key >= 0 && (!at || s_tap_until < at)) {
        at = s_tap_until;
    }
    return !at ? -1 : at <= now ? 0 : (int32_t)(at - now);
}
