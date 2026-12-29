/*
 * game_tune.c — tunes for games (pda.h revision 66, docs/games.md): music written as text (a
 * small MML) in three voices. With a speaker free (os/aout.c: no music or voice memo playing)
 * the voices are square waves mixed at 48 kHz; otherwise the buzzer plays one voice at a time,
 * an effect (voices 1-2) before the music (voice 0). Quiet when the user's sounds are off.
 */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/aout.h"
#include "os/audio.h"
#include "os/game.h"
#include "os/media.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/sounds.h"
#include "os/volume.h"
#include "os/tune.h"

#define NOTES_MAX 1000

typedef tune_note_t note_t;

typedef struct {
    note_t *notes; /* from pda_malloc */
    int count, at;
    bool loop, on;
    uint64_t note_end; /* buzzer: when the note playing ends */
    uint32_t left;     /* speaker: samples of this note left */
    uint32_t phase;    /* 16.16 of a period */
} voice_t;

static voice_t s_v[PDA_TUNE_VOICES];
static bool s_speaker;   /* aout_start() was ours */
static int s_buzz = -1;  /* the voice on the buzzer */

void game_tune_reset(void)
{
    if (s_speaker) {
        aout_stop();
        s_speaker = false;
    }
    if (s_buzz >= 0) {
        hal_tones(NULL, 0, 0);
    }
    s_buzz = -1;
    memset(s_v, 0, sizeof(s_v)); /* the app heap went */
}

static bool allowed(void)
{
    const os_app_t *app = os_current_app(); /* in Do Not Disturb, as the game's choice */
    return (snd_allowed(app ? app->name : "", VOL_MEDIA) & SND_SOUND) && (snd_mode() & SND_SOUND);
}

/* Whether the speaker can be used now: there, and not playing music or a voice memo. */
static bool speaker_free(void)
{
    if (s_speaker) {
        return true;
    }
    int k = aout_current();
    if (k != AOUT_SPEAKER && k != AOUT_HEADPHONES && k != AOUT_BLUETOOTH) {
        return false;
    }
    return !media_playing() && !audio_playing();
}

static void buzz(int v)
{
    voice_t *vo = &s_v[v];
    const note_t *n = &vo->notes[vo->at];
    hal_tone_t t = {n->hz && n->vol ? n->hz : 0, n->ms, false};
    hal_tones(&t, 1, 1);
    vo->note_end = hal_time_ms() + n->ms;
    s_buzz = v;
}

int pda_tune_play(int voice, const char *notes, bool loop)
{
    if (voice < 0 || voice >= PDA_TUNE_VOICES || !notes) {
        return PDA_E_INVAL;
    }
    voice_t *v = &s_v[voice];
    note_t *buf = pda_malloc(sizeof(note_t) * NOTES_MAX);
    if (!buf) {
        return PDA_E_NOMEM;
    }
    int n = tune_parse(notes, buf, NOTES_MAX);
    if (n < 0) {
        pda_free(buf);
        return n;
    }
    pda_free(v->notes);
    v->notes = pda_realloc(buf, sizeof(note_t) * (size_t)(n > 0 ? n : 1));
    if (!v->notes) {
        v->notes = buf;
    }
    v->count = n;
    v->at = 0;
    v->loop = loop;
    v->on = n > 0 && allowed();
    v->phase = 0;
    v->left = n > 0 ? (uint32_t)v->notes[0].ms * 48 : 0;
    if (!v->on) {
        return PDA_OK;
    }
    if (speaker_free()) {
        if (!s_speaker) {
            s_speaker = aout_start();
        }
        if (s_speaker) {
            game_tune_tick();
            pda_rt_arm();
            return PDA_OK;
        }
    }
    /* the buzzer: an effect before the music */
    if (s_buzz < 0 || voice >= s_buzz) {
        buzz(voice);
    }
    pda_rt_arm();
    return PDA_OK;
}

void pda_tune_stop(int voice)
{
    for (int i = 0; i < PDA_TUNE_VOICES; i++) {
        if (voice == -1 || voice == i) {
            s_v[i].on = false;
            if (s_buzz == i) {
                hal_tones(NULL, 0, 0);
                s_buzz = -1;
            }
        }
    }
}

bool pda_tune_playing(int voice)
{
    return voice >= 0 && voice < PDA_TUNE_VOICES && s_v[voice].on;
}

/* The next note of a voice: false when it is over. */
static bool advance(voice_t *v)
{
    if (++v->at >= v->count) {
        if (!v->loop) {
            v->on = false;
            return false;
        }
        v->at = 0;
    }
    v->left = (uint32_t)v->notes[v->at].ms * 48;
    return true;
}

static void speaker_tick(void)
{
    int16_t lr[256 * 2];
    int room = aout_room(), budget = 48 * 120; /* at most 120 ms ahead */
    while (room >= 256 && budget > 0) {
        for (int i = 0; i < 256; i++) {
            int32_t mix = 0;
            for (int k = 0; k < PDA_TUNE_VOICES; k++) {
                voice_t *v = &s_v[k];
                if (!v->on) {
                    continue;
                }
                if (v->left == 0 && !advance(v)) {
                    continue;
                }
                const note_t *n = &v->notes[v->at];
                if (n->hz && n->vol) {
                    v->phase += (uint32_t)n->hz * 65536u / 48000u;
                    int amp = n->vol * 400;
                    mix += (v->phase & 0x8000u) ? amp : -amp;
                }
                v->left--;
            }
            mix = mix > 32767 ? 32767 : mix < -32767 ? -32767 : mix;
            lr[i * 2] = lr[i * 2 + 1] = (int16_t)mix;
        }
        aout_write(lr, 256);
        room -= 256;
        budget -= 256;
    }
    bool any = false;
    for (int k = 0; k < PDA_TUNE_VOICES; k++) {
        any |= s_v[k].on;
    }
    if (!any) {
        aout_stop();
        s_speaker = false;
    }
}

void game_tune_tick(void)
{
    if (s_speaker) {
        speaker_tick();
        return;
    }
    if (s_buzz < 0) {
        return;
    }
    uint64_t now = hal_time_ms();
    voice_t *v = &s_v[s_buzz];
    if (now < v->note_end) {
        return;
    }
    if (v->on && advance(v)) {
        buzz(s_buzz);
        return;
    }
    s_buzz = -1;
    for (int k = PDA_TUNE_VOICES - 1; k >= 0; k--) { /* the music goes on after an effect */
        if (s_v[k].on) {
            buzz(k);
            return;
        }
    }
}

uint64_t game_tune_due(void)
{
    if (s_speaker) {
        return hal_time_ms() + 40;
    }
    return s_buzz >= 0 ? s_v[s_buzz].note_end : 0;
}
