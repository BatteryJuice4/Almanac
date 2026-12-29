#include "os/sounds.h"

#include <stddef.h>

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alertsnd.h"
#include "os/alertwav.h"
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
/* Messages, rings and alarms are named sounds (os/alertsnd.h): "standard" is what they had. */
#define SND_CALL (-2) /* not one of pda.h's */
#define RING_MS  100000

static alertsnd_t s_snd; /* the named sound being played (UI task only) */
static char s_last_spec[ALERTSND_SPEC];

static char s_hold_app[40], s_hold_spec[ALERTSND_SPEC]; /* snd_alarm_hold() */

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
static bool route(int what, int *volume)
{
    bool rings = what == PDA_SOUND_ALARM || what == SND_CALL;
    int out = snd_out();
    if (alertwav_playing()) {
        alertwav_stop(); /* our own recording: this one replaces it */
    }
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
        *volume = rings ? 90 : v < 30 ? 30 : v;
        hal_tone_out(out, *volume);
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

void snd_init(void)
{
    if (cfg_get_bool("dnd.moved", false)) {
        return;
    }
    /* Quiet hours let alarms be heard: in their schedule the Clock and Date Book still ring. */
    int from, to;
    if (snd_quiet(&from, &to)) {
        alertsnd_set_dnd("clock", ALERTSND_DND_SOUND);
        alertsnd_set_dnd("datebook", ALERTSND_DND_SOUND);
        LOG_I(TAG, "quiet hours are Do Not Disturb's schedule now");
    }
    cfg_set_bool("dnd.moved", true);
    cfg_save();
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

bool snd_dnd_now(void)
{
    return snd_dnd() || snd_quiet_now();
}

bool snd_muted(void)
{
    return (snd_have() & SND_SOUND) && cfg_get_int("voice.volume", 70) <= 0;
}

int snd_allowed(const char *app)
{
    int m = SND_SOUND | SND_SHAKE;
    if (snd_dnd_now()) {
        int c = alertsnd_dnd(app ? app : "");
        m = c == ALERTSND_DND_SOUND ? SND_SOUND | SND_SHAKE : c == ALERTSND_DND_VIBRATE ? SND_SHAKE : 0;
    }
    return m && snd_muted() ? SND_SHAKE : m;
}

/* What a sound the user is choosing may do: everything, also in the schedule's hours, but
 * nothing with the switch on, and muted is muted. */
static int preview_allowed(void)
{
    return snd_dnd() ? 0 : snd_muted() ? SND_SHAKE : SND_SOUND | SND_SHAKE;
}

/* ---- Playing --------------------------------------------------------------------------- */

static bool ringing(void)
{
    return s_ringing && hal_time_ms() < s_until;
}

/* Plays a row of tones `times` over; wav: a recording to play instead of the tones' sound on
 * the speaker (the tones still give the vibration). allow: snd_allowed()'s bits; SND_SHAKE
 * alone vibrates, also with the user's choice at Sound (but not at Off). */
static void play_row(int what, const hal_tone_t *t, int n, int times, const char *wav, int allow)
{
    int have = snd_have(), mode = snd_mode() & have;
    int how = !mode || !allow ? 0 : allow == SND_SHAKE ? have & SND_SHAKE : mode;
    int volume = 0;
    bool rings = what == PDA_SOUND_ALARM || what == SND_CALL;
    if ((how & SND_SOUND) && !route(what, &volume)) {
        how &= ~SND_SOUND;
    }
    bool rec = (how & SND_SOUND) && wav && wav[0] && snd_out() == HAL_TONE_SPEAKER &&
               alertwav_play(wav,
                             !rings || times <= 1        ? 0
                             : what == PDA_SOUND_ALARM ? SND_ALARM_MS
                                                       : RING_MS,
                             volume);
    hal_tone_t out[HAL_TONES_MAX];
    int ms = 0, used = rec ? SND_SOUND : 0;
    for (int i = 0; i < n; i++) {
        out[i] = t[i];
        out[i].hz = (how & SND_SOUND) && !rec ? t[i].hz : 0;
        out[i].shake = (how & SND_SHAKE) && t[i].shake;
        used |= (out[i].hz ? SND_SOUND : 0) | (out[i].shake ? SND_SHAKE : 0);
        ms += t[i].ms;
    }
    if (!used) {
        return;
    }
    if (used & ~(rec ? SND_SOUND : 0)) {
        hal_tones(out, n, times);
    } else {
        hal_tones(NULL, 0, 0);
    }
    uint64_t len = (uint64_t)ms * (uint64_t)times;
    if (rec) {
        uint64_t w = !rings || times <= 1        ? alertwav_ms(wav)
                     : what == PDA_SOUND_ALARM ? SND_ALARM_MS
                                               : RING_MS;
        len = w > len ? w : len;
    }
    s_until = hal_time_ms() + len;
    s_ringing = what == PDA_SOUND_ALARM || what == SND_CALL;
    static const char *const k_name[] = {"", "key", "message", "alarm"};
    static const char *const k_how[] = {"", "sound", "vibration", "sound and vibration"};
    if (what != PDA_SOUND_KEY) {
        LOG_I(TAG, "%s: %s", what == SND_CALL ? "call" : what < 0 ? "beep" : k_name[what], k_how[used]);
    }
    s_last = what;
    s_how = used;
}

static void play(int what, const hal_tone_t *t, int n, int times, int allow)
{
    play_row(what, t, n, times, NULL, allow);
}

/* A named sound (os/alertsnd.h); preview: one round, as the user chooses it. */
static void play_sound(int what, const char *app, const char *spec, int kind, bool preview,
                       int allow)
{
    alertsnd_load(app, spec, kind, &s_snd);
    if (!spec || !spec[0] || !strcmp(spec, "system")) {
        alertsnd_system(kind, s_last_spec, sizeof(s_last_spec)); /* which one that is */
    } else {
        snprintf(s_last_spec, sizeof(s_last_spec), "%s", spec);
    }
    if (s_snd.silent) {
        if (!s_snd.vibrate) {
            LOG_I(TAG, "%s: none", spec); /* "none": nothing at all */
            return;
        }
        /* vibration only: the standard pattern's */
        alertsnd_load("", "standard", kind, &s_snd);
        play_row(what, s_snd.t, s_snd.n, preview ? 1 : s_snd.times, NULL, allow ? SND_SHAKE : 0);
        return;
    }
    play_row(what, s_snd.t, s_snd.n, preview ? 1 : s_snd.times, s_snd.wav, allow);
}

static void start(const char *app, int what, int allow)
{
    switch (what) {
    case PDA_SOUND_KEY:
        if (snd_dnd_now()) {
            break; /* not even a tick */
        }
        if ((snd_mode() & snd_have() & SND_SOUND) && !snd_muted()) {
            play(what, s_tick, N(s_tick), 1, SND_SOUND | SND_SHAKE);
        } else {
            play(what, s_nudge, N(s_nudge), 1, SND_SOUND | SND_SHAKE);
        }
        break;
    case PDA_SOUND_MESSAGE:
        play_sound(what, app, "system", ALERTSND_MESSAGE, false, allow);
        break;
    case PDA_SOUND_ALARM:
        play_sound(what, app, "system", ALERTSND_ALARM, false, allow);
        break;
    default:
        break;
    }
}

void snd_try(int what)
{
    snd_stop();
    start("", what, preview_allowed());
}

void snd_play(int what)
{
    snd_play_app("", what);
}

void snd_play_app(const char *app, int what)
{
    if (what == PDA_SOUND_NONE) {
        snd_stop();
    } else if (what == PDA_SOUND_ALARM || !ringing()) {
        start(app ? app : "", what, snd_allowed(app));
    }
}

void snd_key(void)
{
    if (snd_keys() && hal_time_ms() >= s_until) { /* never over something that matters */
        snd_play(PDA_SOUND_KEY);
    }
}

void snd_beep(const char *app, int hz, int ms)
{
    int allow = snd_allowed(app);
    if (hz <= 0 || ms <= 0 || ringing() || !(allow & SND_SOUND)) {
        return; /* a beep has no vibration */
    }
    hal_tone_t t = {(uint16_t)(hz < 100 ? 100 : hz > 15000 ? 15000 : hz),
                    (uint16_t)(ms > 2000 ? 2000 : ms), false};
    play(-1, &t, 1, 1, allow);
}

void snd_stop(void)
{
    if (hal_time_ms() < s_until) {
        hal_tones(NULL, 0, 0);
    }
    alertwav_stop();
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
    } else if (!ringing()) {
        play_sound(SND_CALL, "", "system", ALERTSND_RING, false, snd_allowed("calls"));
        s_last_ring = true;
    }
}

void snd_ring_from(const char *number)
{
    if (ringing()) {
        return;
    }
    char spec[ALERTSND_SPEC];
    alertsnd_contact(number, ALERTSND_RING, spec, sizeof(spec));
    play_sound(SND_CALL, "", spec[0] ? spec : "system", ALERTSND_RING, false,
               snd_allowed("calls"));
    s_last_ring = true;
}

void snd_notify(const char *app, const char *asked)
{
    if (ringing()) {
        return;
    }
    char spec[ALERTSND_SPEC];
    alertsnd_for_app(app ? app : "", asked, spec, sizeof(spec));
    play_sound(PDA_SOUND_MESSAGE, app, spec, ALERTSND_MESSAGE, false, snd_allowed(app));
}

void snd_text(const char *app, const char *number)
{
    char spec[ALERTSND_SPEC];
    alertsnd_contact(number, ALERTSND_MESSAGE, spec, sizeof(spec));
    if (!spec[0]) {
        snd_notify(app, NULL);
    } else if (!ringing()) {
        play_sound(PDA_SOUND_MESSAGE, "", spec, ALERTSND_MESSAGE, false, snd_allowed(app));
    }
}

void snd_alarm(const char *app, const char *spec)
{
    play_sound(PDA_SOUND_ALARM, "", spec && spec[0] ? spec : "system", ALERTSND_ALARM, false,
               snd_allowed(app));
}

void snd_alarm_hold(const char *app, const char *spec)
{
    snprintf(s_hold_app, sizeof(s_hold_app), "%s", app ? app : "");
    snprintf(s_hold_spec, sizeof(s_hold_spec), "%s", spec ? spec : "");
}

void snd_alarm_held(void)
{
    snd_alarm(s_hold_app, s_hold_spec);
}

void snd_try_sound(const char *app, const char *spec, int kind)
{
    snd_stop();
    play_sound(kind == ALERTSND_RING    ? SND_CALL
               : kind == ALERTSND_ALARM ? PDA_SOUND_ALARM
                                        : PDA_SOUND_MESSAGE,
               app, spec, kind, true, preview_allowed());
    s_ringing = false; /* a preview: any tap may stop it, none is needed */
}

const char *snd_last_sound(void)
{
    return s_last_spec;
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
