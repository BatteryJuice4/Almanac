/*
 * tones.c — hal_tones(): plays a row of tones on the buzzer or the built-in speaker, with the
 * vibration motor, in a small task of its own, so a ringing alarm keeps its rhythm while the
 * OS draws. The task is made with the first tone and sleeps when there is nothing to play.
 *
 * On the speaker (hal_tone_out(HAL_TONE_SPEAKER), docs/audio-out.md "Alerts on the
 * speaker") each tone is made here as samples, a sine with 2 ms edges so it never clicks,
 * written to the codec through hal_aout_* (always the speaker, so an alarm rings with
 * headphones in). The task holds the codec only while a row plays, and only while the OS's
 * own sound (os/aout.c) is stopped: aout_start() calls hal_tones_free() first.
 *
 * A device may have a buzzer, the speaker, both or neither (hal_tone_outs()); the OS picks.
 */
#include <math.h>
#include <string.h>

#include "hal.h"
#include "port.h"

#if PDA_HAS_BUZZER || PDA_HAS_VIBRATE || PDA_HAS_AOUT

#define TAG         "tones"
#define TONES_STACK 1536

/* On the speaker */
#define RATE      HAL_AOUT_RATE
#define CHUNK     128      /* frames made at a time (s_buf) */
#define AHEAD     1024     /* frames written ahead of the codec at most: ~21 ms */
#define EDGE      96       /* frames of fade in and out: 2 ms */
#define AMP       20000    /* the sine's height, of 32767 */
#define SINE_BITS 8

typedef struct {
    hal_tone_t t[HAL_TONES_MAX];
    int n, times;
} row_t;

static row_t s_next; /* what to play now; guarded by port_critical */
static row_t s_row;  /* the task's copy of it (not on its small stack) */
static port_sem_t s_new;
static volatile int s_out = PDA_HAS_BUZZER ? HAL_TONE_BUZZER : HAL_TONE_SPEAKER;
static volatile int s_volume = 80;

static port_sem_t s_freed;          /* given each time the task lets the codec go */
static volatile bool s_spk;         /* the task has the codec */
static int16_t s_sine[1 << SINE_BITS];
static int16_t s_buf[CHUNK * 2];
static uint32_t s_phase, s_written; /* on the speaker: where the wave is, frames sent */

/* ---- The speaker ------------------------------------------------------------------------- */

static bool speaker_open(void)
{
    if (s_spk) {
        return true;
    }
    s_spk = true; /* taken before it starts, so hal_tones_free() waits for it meanwhile */
    if (!(hal_aout_caps() & HAL_AOUT_SPEAKER) || !hal_aout_start(HAL_AOUT_SPEAKER)) {
        LOG_W(TAG, "the speaker would not start");
        s_spk = false;
        return false;
    }
    if (!s_sine[1 << (SINE_BITS - 2)]) { /* made once: a quarter of the way up is the top */
        for (int i = 0; i < (1 << SINE_BITS); i++) {
            s_sine[i] = (int16_t)(AMP * sinf((float)i * 6.2831853f / (float)(1 << SINE_BITS)));
        }
    }
    hal_aout_volume(s_volume);
    s_phase = 0;
    s_written = 0;
    return true;
}

static void speaker_close(void)
{
    if (s_spk) {
        hal_aout_stop();
        s_spk = false;
    }
    port_sem_give(s_freed);
}

/* Frames sent and not yet played. */
static uint32_t queued(void)
{
    uint32_t played = hal_aout_played();
    return s_written > played ? s_written - played : 0;
}

/* n frames of the tone hz (0: silence), at frame `at` of `len`: faded in and out at the
 * edges. */
static void make(int n, int hz, uint32_t at, uint32_t len)
{
    uint32_t step = (uint32_t)(((uint64_t)hz << 32) / RATE);
    for (int i = 0; i < n; i++, at++) {
        int32_t v = 0;
        if (hz) {
            v = s_sine[s_phase >> (32 - SINE_BITS)];
            uint32_t edge = at < len - at ? at : len - at;
            if (edge < EDGE) {
                v = v * (int32_t)edge / EDGE;
            }
            s_phase += step;
        }
        s_buf[i * 2] = s_buf[i * 2 + 1] = (int16_t)v;
    }
}

/* Plays one tone of ms; true if a new row came meanwhile (it stops at once). */
static bool speak(int hz, int ms)
{
    uint32_t len = (uint32_t)ms * (RATE / 1000), at = 0;
    if (!hz) {
        s_phase = 0; /* the next tone starts on the zero line */
    }
    while (at < len) {
        uint32_t q = queued();
        int room = hal_aout_room();
        int n = (int)(len - at);
        n = n > CHUNK ? CHUNK : n;
        n = n > room ? room : n;
        int ahead = q < AHEAD ? (int)(AHEAD - q) : 0;
        n = n > ahead ? ahead : n;
        if (n <= 0) {
            /* Wait (blocked, not polling) for about a chunk to play. */
            if (port_sem_take(s_new, (CHUNK * 1000 + RATE - 1) / RATE)) {
                return true;
            }
            continue;
        }
        make(n, hz, at, len);
        int put = hal_aout_write(s_buf, n);
        s_written += (uint32_t)put;
        at += (uint32_t)put;
        if (put < n && port_sem_take(s_new, 1)) {
            return true;
        }
    }
    return false;
}

/* After the last tone: waits for what was sent to be heard. True if a new row came. */
static bool drain(void)
{
    for (int guard = 0; guard < 20 && queued() > 0; guard++) {
        uint32_t ms = queued() * 1000 / RATE + 1;
        if (port_sem_take(s_new, ms)) {
            return true;
        }
    }
    return false;
}

/* ---- The task ---------------------------------------------------------------------------- */

static void quiet(void)
{
    hal_buzzer(0);
    hal_vibrate(false);
    speaker_close();
}

static bool row_sounds(const row_t *r)
{
    for (int i = 0; i < r->n; i++) {
        if (r->t[i].hz) {
            return true;
        }
    }
    return false;
}

static void tones_task(void *arg)
{
    (void)arg;
    for (;;) {
        quiet();
        port_sem_take(s_new, PORT_FOREVER);
        bool again = true;
        while (again) {
            again = false;
            uint32_t st = port_critical_enter();
            s_row = s_next;
            int out = s_out;
            port_critical_exit(st);
            const row_t *r = &s_row; /* s_next may change meanwhile; s_row only here */
            bool spk = out == HAL_TONE_SPEAKER && r->times > 0 && row_sounds(r) && speaker_open();
            if (!spk) {
                speaker_close(); /* a row for the buzzer after one for the speaker */
            }
            for (int k = 0; k < r->times && !again; k++) {
                for (int i = 0; i < r->n && !again; i++) {
                    hal_vibrate(r->t[i].shake);
                    if (spk) {
                        again = speak(r->t[i].hz, r->t[i].ms);
                    } else {
                        hal_buzzer(out == HAL_TONE_BUZZER ? r->t[i].hz : 0);
                        again = port_sem_take(s_new, r->t[i].ms); /* something else to play */
                    }
                }
            }
            if (spk && !again) {
                hal_vibrate(false);
                again = drain();
            }
        }
    }
}

static bool task_ready(void)
{
    if (s_new) {
        return true;
    }
    s_new = port_sem_new();
    s_freed = port_sem_new();
    if (!s_new || !s_freed || !port_task("tones", tones_task, NULL, TONES_STACK, PORT_PRIO_HIGH)) {
        LOG_E(TAG, "no room for the task");
        s_new = NULL;
        return false;
    }
    return true;
}

void hal_tones(const hal_tone_t *t, int n, int times)
{
    if (!s_new && n <= 0) {
        return;
    }
    if (!task_ready()) {
        return;
    }
    n = n < 0 ? 0 : n > HAL_TONES_MAX ? HAL_TONES_MAX : n;
    uint32_t st = port_critical_enter();
    if (n) {
        memcpy(s_next.t, t, (size_t)n * sizeof(*t));
    }
    s_next.n = n;
    s_next.times = n ? times : 0;
    port_critical_exit(st);
    port_sem_give(s_new);
}

int hal_tone_outs(void)
{
    return (PDA_HAS_BUZZER ? HAL_TONE_BUZZER : 0) |
           ((hal_aout_caps() & HAL_AOUT_SPEAKER) ? HAL_TONE_SPEAKER : 0);
}

void hal_tone_out(int where, int volume)
{
    s_volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    s_out = where == HAL_TONE_SPEAKER ? HAL_TONE_SPEAKER : HAL_TONE_BUZZER;
}

void hal_tones_free(void)
{
    if (!s_new || !s_spk) {
        return;
    }
    while (port_sem_take(s_freed, 0)) { /* old news */
    }
    hal_tones(NULL, 0, 0);
    if (!port_sem_take(s_freed, 200) && s_spk) {
        LOG_W(TAG, "the speaker was not let go");
    }
}

#else

void hal_tones(const hal_tone_t *t, int n, int times)
{
    (void)t;
    (void)n;
    (void)times;
}

int hal_tone_outs(void)
{
    return 0;
}

void hal_tone_out(int where, int volume)
{
    (void)where;
    (void)volume;
}

void hal_tones_free(void)
{
}

#endif
