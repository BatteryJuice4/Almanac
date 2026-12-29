#include "os/sounds.h"

#include <stddef.h>

#include "hal.h"
#include "os/aout.h"
#include "os/cfg.h"
#include "os/part.h"
#include "os/tz.h"
#include "pda.h"

#define TAG "sound"

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* Around 2 to 4 kHz, where small piezos are loudest. */
static const hal_tone_t s_tick[] = {{4000, 8, false}};
static const hal_tone_t s_nudge[] = {{0, 20, true}}; /* the tick of a device with no sound */
static const hal_tone_t s_message[] = {{2400, 90, true}, {0, 60, true}, {3200, 130, true}};
static const hal_tone_t s_alarm[] = {{3000, 120, true}, {0, 80, true},  {3000, 120, true},
                                     {0, 80, true},     {3000, 120, true}, {0, 900, false}};

static const hal_tone_t s_call[] = {{2600, 70, true},  {3100, 70, true}, {2600, 70, true}, {3100, 70, true},
                                    {0, 120, false},   {3100, 140, true}, {2600, 140, true}, {0, 1800, false}};
_Static_assert(N(s_call) <= HAL_TONES_MAX, "the ring fits");
#define SND_CALL (-2) /* not one of pda.h's */

static uint64_t s_until;  /* when what plays now ends */
static bool s_ringing;    /* it is an alarm or a call */
static bool s_last_ring;  /* the call's */
static int s_last, s_how; /* snd_last() */

int snd_have(void)
{
    return (part_src(PDA_FEAT_SOUND) ? SND_SOUND : 0) |
           (part_src(PDA_FEAT_VIBRATE) ? SND_SHAKE : 0);
}

int snd_outs(void)
{
    return hal_tone_outs();
}

int snd_out(void)
{
    int outs = snd_outs();
    int want = (int)cfg_get_int("sound.out", HAL_TONE_BUZZER);
    return outs & want ? want : outs & HAL_TONE_BUZZER ? HAL_TONE_BUZZER : outs ? HAL_TONE_SPEAKER : 0;
}

void snd_set_out(int where)
{
    cfg_set_int("sound.out", where == HAL_TONE_SPEAKER ? HAL_TONE_SPEAKER : HAL_TONE_BUZZER);
}

/* Tells the tone player where this sound goes; false if it can't be heard now (the speaker
 * is playing an app's sound and this is not worth stopping it for). */
static bool route(int what)
{
    bool rings = what == PDA_SOUND_ALARM || what == SND_CALL;
    int out = snd_out();
    if (out == HAL_TONE_SPEAKER) {
        if (aout_busy()) {
            if (!rings) {
                return false;
            }
            LOG_I(TAG, "stopping what plays for the %s", what == SND_CALL ? "call" : "alarm");
            aout_interrupt();
        }
        /* An alarm loud enough to wake to; the rest as the speaker's own volume, never silent. */
        int v = (int)cfg_get_int("voice.volume", 70);
        hal_tone_out(out, rings ? 90 : v < 30 ? 30 : v);
    } else {
        hal_tone_out(HAL_TONE_BUZZER, 0);
    }
    return true;
}

int snd_mode(void)
{
    return (int)cfg_get_int("sound.mode", SND_SOUND | SND_SHAKE) & (SND_SOUND | SND_SHAKE);
}

void snd_set_mode(int mode)
{
    cfg_set_int("sound.mode", mode & (SND_SOUND | SND_SHAKE));
}

bool snd_keys(void)
{
    return cfg_get_bool("sound.keys", false);
}

void snd_set_keys(bool on)
{
    cfg_set_bool("sound.keys", on);
}

bool snd_quiet(int *from, int *to)
{
    *from = (int)cfg_get_int("sound.quiet_from", 22 * 60);
    *to = (int)cfg_get_int("sound.quiet_to", 7 * 60);
    return cfg_get_bool("sound.quiet", false);
}

void snd_set_quiet(bool on, int from, int to)
{
    cfg_set_bool("sound.quiet", on);
    cfg_set_int("sound.quiet_from", from);
    cfg_set_int("sound.quiet_to", to);
}

bool snd_quiet_now(void)
{
    int from, to;
    if (!snd_quiet(&from, &to) || from == to) {
        return false;
    }
    int now = (int)(((tz_now() % 86400) + 86400) % 86400 / 60);
    return from < to ? now >= from && now < to : now >= from || now < to;
}

bool snd_dnd(void)
{
    return cfg_get_bool("sound.dnd", false);
}

void snd_set_dnd(bool on)
{
    if (on == snd_dnd()) {
        return;
    }
    cfg_set_bool("sound.dnd", on);
    cfg_save();
    if (on) {
        snd_stop();
    }
    LOG_I(TAG, "do not disturb: %s", on ? "on" : "off");
    evt_post_simple(EVT_NOTIFY);
}

/* ---- Playing --------------------------------------------------------------------------- */

static bool ringing(void)
{
    return s_ringing && hal_time_ms() < s_until;
}

static void play(int what, const hal_tone_t *t, int n, int times)
{
    int how = snd_dnd() ? 0 : snd_mode() & snd_have();
    if ((how & SND_SOUND) && !route(what)) {
        how &= ~SND_SOUND;
    }
    hal_tone_t out[HAL_TONES_MAX];
    int ms = 0, used = 0;
    for (int i = 0; i < n; i++) {
        out[i] = t[i];
        out[i].hz = how & SND_SOUND ? t[i].hz : 0;
        out[i].shake = (how & SND_SHAKE) && t[i].shake;
        used |= (out[i].hz ? SND_SOUND : 0) | (out[i].shake ? SND_SHAKE : 0);
        ms += t[i].ms;
    }
    if (!used) {
        return;
    }
    hal_tones(out, n, times);
    s_until = hal_time_ms() + (uint64_t)(ms * times);
    s_ringing = what == PDA_SOUND_ALARM || what == SND_CALL;
    static const char *const k_name[] = {"", "key", "message", "alarm"};
    static const char *const k_how[] = {"", "sound", "vibration", "sound and vibration"};
    if (what != PDA_SOUND_KEY) {
        LOG_I(TAG, "%s: %s", what == SND_CALL ? "call" : what < 0 ? "beep" : k_name[what], k_how[used]);
    }
    s_last = what;
    s_how = used;
}

static void start(int what)
{
    switch (what) {
    case PDA_SOUND_KEY:
        if (snd_mode() & snd_have() & SND_SOUND) {
            play(what, s_tick, N(s_tick), 1);
        } else {
            play(what, s_nudge, N(s_nudge), 1);
        }
        break;
    case PDA_SOUND_MESSAGE:
        play(what, s_message, N(s_message), 1);
        break;
    case PDA_SOUND_ALARM:
        play(what, s_alarm, N(s_alarm), SND_ALARM_MS / 1420); /* a round is 1.42 s */
        break;
    default:
        break;
    }
}

void snd_try(int what)
{
    snd_stop();
    start(what);
}

void snd_play(int what)
{
    if (what == PDA_SOUND_NONE) {
        snd_stop();
    } else if (what == PDA_SOUND_ALARM || (!ringing() && !snd_quiet_now())) {
        start(what);
    }
}

void snd_key(void)
{
    if (snd_keys() && hal_time_ms() >= s_until) { /* never over something that matters */
        snd_play(PDA_SOUND_KEY);
    }
}

void snd_beep(int hz, int ms)
{
    if (hz <= 0 || ms <= 0 || ringing() || snd_quiet_now()) {
        return;
    }
    hal_tone_t t = {(uint16_t)(hz < 100 ? 100 : hz > 15000 ? 15000 : hz),
                    (uint16_t)(ms > 2000 ? 2000 : ms), false};
    play(-1, &t, 1, 1);
}

void snd_stop(void)
{
    if (hal_time_ms() < s_until) {
        hal_tones(NULL, 0, 0);
    }
    s_until = 0;
    s_ringing = false;
}

void snd_ring(bool on)
{
    if (!on) {
        if (ringing() && s_last_ring) {
            snd_stop();
        }
        s_last_ring = false;
    } else if (!ringing() && !snd_quiet_now()) {
        play(SND_CALL, s_call, N(s_call), 40); /* a round is 2.5 s: longer than any network rings */
        s_last_ring = true;
    }
}

void snd_finish(void)
{
    uint64_t now = hal_time_ms();
    if (!ringing() && now < s_until) {
        hal_delay_us((unsigned)(s_until - now) * 1000u);
    }
    snd_stop();
}

void snd_handle(const evt_t *e)
{
    if ((e->type == EVT_PEN_DOWN || e->type == EVT_KEY_DOWN) && ringing()) {
        LOG_I(TAG, "silenced");
        snd_stop();
    }
}

int snd_last(int *how)
{
    int w = s_last;
    *how = s_how;
    s_last = s_how = 0;
    return w;
}
