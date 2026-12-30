/*
 * screenrd.c — the screen reader (screenrd.h).
 */
#include "os/screenrd.h"

#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/os.h"
#include "os/readtext.h"
#include "os/speech.h"
#include "ui/say.h"

#define TAG "screenrd"
#define TEXT_MAX 400
#define QUIET_CLOSE_MS 20000u /* its own voice closes after this long with nothing to say */

static bool s_on;
static char s_text[TEXT_MAX];
static int s_len;
static bool s_pending;
static bool s_own;         /* its own voice is open */
static uint64_t s_close_at; /* when its own voice closes (0: speaking, or none) */
static char s_last[TEXT_MAX]; /* what it last began to say */

static void take_text(const char *text, bool add)
{
    if (os_background()) {
        return;
    }
    if (!add || !s_pending) {
        s_len = 0;
    }
    if (s_len && s_len < TEXT_MAX - 3) {
        memcpy(s_text + s_len, ". ", 2); /* a pause between the two */
        s_len += 2;
    }
    size_t n = strlen(text);
    if (n > (size_t)(TEXT_MAX - 1 - s_len)) {
        n = (size_t)(TEXT_MAX - 1 - s_len);
    }
    memcpy(s_text + s_len, text, n);
    s_len += (int)n;
    s_text[s_len] = '\0';
    s_pending = s_len > 0;
}

static void listen(int ev, uint32_t value)
{
    (void)value;
    if (ev == SPEECH_EV_CLOSED) {
        s_own = false;
        s_close_at = 0;
    } else if ((ev == SPEECH_EV_DONE || ev == SPEECH_EV_STOPPED) && s_own) {
        s_close_at = hal_time_ms() + QUIET_CLOSE_MS;
    }
}

static void *take(size_t size)
{
    return os_app_take_top(size);
}

static void give(void *p)
{
    os_app_give_top(p);
}

void screenrd_set(bool on)
{
    s_on = on;
    ui_say_hook = on ? take_text : NULL;
    if (on) {
        ui_say_settle(); /* turned on where the user is: not the screen's title again */
    }
    if (!on) {
        s_pending = false;
        if (speech_is_aside()) {
            speech_close();
        } else {
            speech_aside_quiet();
        }
    }
}

void screenrd_init(void)
{
    screenrd_set_touch(cfg_get_bool("access.reader_touch", false));
    screenrd_set(cfg_get_bool("access.reader", false));
}

void screenrd_set_touch(bool on)
{
    ui_say_touch = on;
}

bool screenrd_touch(void)
{
    return ui_say_touch;
}

bool screenrd_on(void)
{
    return s_on;
}

bool screenrd_announce(const char *text)
{
    if (os_background() || !readtext_voice()) {
        return false; /* nobody there, or no voice on the card */
    }
    s_pending = false;
    take_text(text, false);
    return s_pending;
}

bool screenrd_saying(void)
{
    return s_pending || (speech_is_aside() && speech_busy());
}

void screenrd_check(void)
{
    if (s_on) {
        ui_say_check(); /* another screen, or the keys moved */
    }
    if (!s_pending) {
        if (s_own && s_close_at && hal_time_ms() >= s_close_at && !speech_busy()) {
            speech_close(); /* quiet a while: its memory back */
        }
        return;
    }
    s_pending = false;
    memcpy(s_last, s_text, (size_t)s_len + 1);
    LOG_I(TAG, "says \"%s\"", s_last);
    if (!speech_is_open()) {
        const char *voice = readtext_voice();
        if (!voice) {
            return; /* no voice on the card: nothing to say it with */
        }
        int err = speech_open_aside(voice, take, give, listen);
        if (err != SPEECH_OK) {
            LOG_W(TAG, "no voice: %s", speech_err_text(err));
            return;
        }
        s_own = true;
    }
    s_close_at = 0;
    if (!speech_aside_say(s_text, s_len, listen)) {
        LOG_I(TAG, "the app is reading aloud: quiet");
    }
}

int32_t screenrd_wait_ms(void)
{
    if (s_pending) {
        return 0;
    }
    if (s_own && s_close_at) {
        uint64_t now = hal_time_ms();
        return now >= s_close_at ? 0 : (int32_t)(s_close_at - now);
    }
    return -1;
}

void screenrd_app_stop(void)
{
    s_pending = false;
    if (speech_is_aside() && speech_in_app_memory()) {
        speech_close(); /* the far end of the app heap: the next app's */
    }
}

const char *screenrd_last(void)
{
    return s_last;
}
