#include "os/evt.h"
#include "os/hidkey.h"
#include "os/keypad.h"

#include <ctype.h>
#include <string.h>

#include "hal.h"

static evt_t s_queue[EVT_QUEUE_LEN];
static volatile unsigned s_head; /* next slot to write */
static volatile unsigned s_tail; /* next slot to read */
static volatile unsigned s_overflows;

_Static_assert((EVT_QUEUE_LEN & (EVT_QUEUE_LEN - 1)) == 0, "EVT_QUEUE_LEN must be 2^n");

void evt_init(void)
{
    uint32_t st = hal_critical_enter();
    s_head = s_tail = 0;
    s_overflows = 0;
    hal_critical_exit(st);
}

bool evt_post(const evt_t *e)
{
    bool ok;
    uint32_t st = hal_critical_enter();
    if (s_head - s_tail >= EVT_QUEUE_LEN) {
        s_overflows++;
        ok = false;
    } else {
        s_queue[s_head & (EVT_QUEUE_LEN - 1)] = *e;
        s_head++;
        ok = true;
    }
    hal_critical_exit(st);
    if (ok) {
        hal_signal_event();
    }
    return ok;
}

bool evt_post_pen(evt_type_t type, int x, int y)
{
    evt_t e = {.type = (uint16_t)type, .time_ms = (uint32_t)hal_time_ms()};
    e.pen.x = (int16_t)x;
    e.pen.y = (int16_t)y;
    return evt_post(&e);
}

static volatile unsigned s_held; /* hardware buttons down, as their parts last said */

unsigned evt_keys_held(void)
{
    return s_held;
}

void evt_keys_forget(void)
{
    s_held = 0;
}

bool evt_post_key(evt_type_t type, evt_key_t code)
{
    if (code < KEY_HW_COUNT && code < 32) {
        if (type == EVT_KEY_DOWN) {
            s_held |= 1u << code;
        } else if (type == EVT_KEY_UP) {
            s_held &= ~(1u << code);
        }
    }
    evt_t e = {.type = (uint16_t)type, .time_ms = (uint32_t)hal_time_ms()};
    e.key.code = (uint16_t)code;
    return evt_post(&e);
}

void evt_post_key_cooked(evt_key_t code)
{
    evt_t e = {.type = EVT_KEY_DOWN, .pad = EVT_COOKED, .time_ms = (uint32_t)hal_time_ms()};
    e.key.code = (uint16_t)code;
    evt_post(&e);
    e.type = EVT_KEY_UP;
    evt_post(&e);
}

bool evt_post_simple(evt_type_t type)
{
    evt_t e = {.type = (uint16_t)type, .time_ms = (uint32_t)hal_time_ms()};
    return evt_post(&e);
}

bool evt_post_ctl(evt_type_t type, unsigned id, int value)
{
    evt_t e = {.type = (uint16_t)type, .time_ms = (uint32_t)hal_time_ms()};
    e.ctl.id = (uint16_t)id;
    e.ctl.value = (int16_t)value;
    return evt_post(&e);
}

bool evt_post_char(unsigned ch)
{
    evt_t e = {.type = EVT_CHAR, .time_ms = (uint32_t)hal_time_ms()};
    e.key.code = (uint16_t)ch;
    return evt_post(&e);
}

bool evt_poll(evt_t *out)
{
    bool ok = false;
    uint32_t st = hal_critical_enter();
    if (s_head != s_tail) {
        *out = s_queue[s_tail & (EVT_QUEUE_LEN - 1)];
        s_tail++;
        ok = true;
    }
    hal_critical_exit(st);
    return ok;
}

/* evt_poll() without a phone's raw keys: what they mean comes after them. */
static bool poll_cooked(evt_t *out)
{
    while (evt_poll(out)) {
        if (!keypad_take(out)) {
            return true;
        }
    }
    return false;
}

void evt_get(evt_t *out, int32_t timeout_ms)
{
    uint64_t start = hal_time_ms();
    for (;;) {
        uint64_t now = hal_time_ms();
        hidkey_tick(now); /* a held keyboard key repeats */
        keypad_tick(now); /* and a phone's */
        if (poll_cooked(out)) {
            return;
        }
        int32_t left = timeout_ms;
        if (timeout_ms >= 0) {
            uint64_t gone = now - start;
            left = gone >= (uint64_t)timeout_ms ? 0 : (int32_t)((uint64_t)timeout_ms - gone);
        }
        int32_t rep = hidkey_next_ms(now), kp = keypad_next_ms(now);
        rep = kp >= 0 && (rep < 0 || kp < rep) ? kp : rep;
        bool for_repeat = rep >= 0 && (left < 0 || rep < left);
        hal_wait_for_event(for_repeat ? rep : left);
        if (poll_cooked(out)) {
            return;
        }
        if (!for_repeat && (timeout_ms < 0 || hal_time_ms() - start >= (uint64_t)timeout_ms ||
                            hal_keypad() == HAL_KEYPAD_NONE)) {
            memset(out, 0, sizeof(*out));
            out->type = EVT_NIL;
            out->time_ms = (uint32_t)hal_time_ms();
            return;
        }
    }
}

unsigned evt_pending(void)
{
    return s_head - s_tail;
}

unsigned evt_overflows(void)
{
    return s_overflows;
}

static const char *const s_type_names[] = {
    "nil",        "penDown",   "penMove",   "penUp",     "keyDown",   "keyUp",      "appStop",
    "char",       "ctlSelect", "ctlRepeat", "lstSelect", "popSelect", "sclChanged", "tblSelect",
    "fldChanged", "menu",      "redraw",    "usb",       "ir",        "wifi",       "bt",
    "exp",        "nfc",       "power",     "wheel",     "irda",       "net",        "mail",
    "command",
    "row_hold",
    "row_moved",
    "notify",
    "tblSort",
    "macro",
    "appnet",
    "part",
    "feature",
    "reminder",
    "aout",
    "quicknote",
    "fldLink",
    "toast",
    "linknet",
    "radio",
    "speech",
    "describe",
};

static const char *const s_key_names[] = {
    "none", "power", "app1",  "app2", "app3", "app4", "up",
    "down", "left",  "right",
    "soft1", "soft2", "ok", "call", "end", "back", "volup", "voldown",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "star", "hash", "lid",
    "home", "menu", "calc", "find",
};

_Static_assert(sizeof(s_type_names) / sizeof(s_type_names[0]) == EVT_COUNT, "event names");
_Static_assert(sizeof(s_key_names) / sizeof(s_key_names[0]) == KEY_COUNT, "key names");

const char *evt_type_name(evt_type_t t)
{
    return (unsigned)t < EVT_COUNT ? s_type_names[t] : "?";
}

const char *evt_key_name(evt_key_t k)
{
    return (unsigned)k < KEY_COUNT ? s_key_names[k] : "?";
}

static bool str_ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
    }
    return *a == *b;
}

evt_key_t evt_key_from_name(const char *name)
{
    for (int k = 1; k < KEY_COUNT; k++) {
        if (str_ieq(name, s_key_names[k])) {
            return (evt_key_t)k;
        }
    }
    return KEY_NONE;
}
