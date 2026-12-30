/*
 * announce.c — things said aloud without the screen reader (announce.h).
 */
#include "os/announce.h"

#include <stdio.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/screenrd.h"
#include "os/speech.h"
#include "os/tr.h"
#include "os/tz.h"
#include "ui/form.h"

#define TAG "announce"
#define REMIND_MAX_MS 15000

static bool s_time, s_msgs, s_remind;
static bool s_down;        /* Volume down is held, its press taken */
static bool s_said;        /* ... and the time was said for it */
static uint64_t s_down_at;

void announce_init(void)
{
    s_time = cfg_get_bool("speak.time", false);
    s_msgs = cfg_get_bool("speak.msgs", false);
    s_remind = cfg_get_bool("speak.remind", false);
}

bool announce_time_on(void)
{
    return s_time;
}

bool announce_msgs_on(void)
{
    return s_msgs;
}

bool announce_remind_on(void)
{
    return s_remind;
}

void announce_set(bool time, bool msgs, bool remind)
{
    s_time = time;
    s_msgs = msgs;
    s_remind = remind;
    cfg_set_bool("speak.time", time);
    cfg_set_bool("speak.msgs", msgs);
    cfg_set_bool("speak.remind", remind);
    cfg_save();
}

void announce_msg(const char *text)
{
    if (s_msgs && text && *text) {
        screenrd_announce(text);
    }
}

void announce_remind(const char *text)
{
    if (!s_remind || !text || !*text || !screenrd_announce(text)) {
        return;
    }
    /* Heard before the alarm's sound, which would stop it: until it is said or a tap. */
    uint64_t end = hal_time_ms() + REMIND_MAX_MS;
    evt_t e;
    while (hal_time_ms() < end && (screenrd_saying() || speech_busy()) && ui_modal_get(&e, 200)) {
        if (e.type == EVT_PEN_DOWN || e.type == EVT_KEY_DOWN || e.type == EVT_CHAR) {
            speech_aside_quiet();
            break;
        }
    }
}

void announce_time_text(char *out, int cap)
{
    dt_t t;
    dt_from_secs(tz_now(), &t);
    char tm[16], date[40];
    dt_format_time(t.hour, t.min, tm, sizeof(tm));
    dt_format_date_full(t.year, t.month, t.day, date, sizeof(date));
    snprintf(out, (size_t)cap, "%s, %s", tm, date);
}

int announce_key(const evt_t *e)
{
    if (!s_time || e->key.code != KEY_VOL_DOWN) {
        return ANNOUNCE_NOT;
    }
    if (e->type == EVT_KEY_DOWN) {
        s_down = true;
        s_said = false;
        s_down_at = hal_time_ms();
        return ANNOUNCE_TAKEN; /* the volume when let go, if not held */
    }
    if (e->type == EVT_KEY_UP && s_down) {
        s_down = false;
        return s_said ? ANNOUNCE_TAKEN : ANNOUNCE_VOLUME; /* a short press: the volume after all */
    }
    return ANNOUNCE_NOT;
}

int32_t announce_wait_ms(void)
{
    if (!s_down || s_said) {
        return -1;
    }
    uint64_t gone = hal_time_ms() - s_down_at;
    return gone >= ANNOUNCE_HOLD_MS ? 0 : (int32_t)(ANNOUNCE_HOLD_MS - gone);
}

void announce_tick(void)
{
    if (!s_down || s_said || hal_time_ms() - s_down_at < ANNOUNCE_HOLD_MS ||
        !((evt_keys_held() >> KEY_VOL_DOWN) & 1u)) {
        return; /* (let go meanwhile: its release comes next, a short press) */
    }
    s_said = true;
    char text[80];
    announce_time_text(text, sizeof(text));
    LOG_I(TAG, "the time: %s", text);
    screenrd_announce(text);
}
