/*
 * audio_fake.c — a simulated audio module (docs/audio.md), and the camera module's
 * microphone. It runs the module's own code (modules/audio/src/audmod.c) with a made-up
 * microphone and a speaker that only counts, on the simulator's module UART.
 *
 * Scripts plug it in with `exp insert audio` (or `exp insert camera`: microphone only)
 * and then:
 *   audio tone HZ [TENTHS]  a steady tone instead (0: the voice again)
 *   audio level PCT        how loud the sound in front of the microphone is (0 = quiet)
 *   audio drop N           loses the module's next N frames on the wire
 *   audio played MIN MAX   checks the speaker has played MIN..MAX ms since the last check
 *   audio volume PCT       checks the speaker's volume
 */
#include "audio_fake.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audmod.h"
#include "hal.h"
#include "sim.h"

#define PI 3.14159265358979323846

static bool s_in;
static uint8_t s_caps;
static char s_name[AUD_NAME_MAX + 1];
static audmod_t s_mod;
static int s_level = 40;
static double s_tone; /* Hz, 0 = the voice */
static int s_drop;
static uint32_t s_phase;  /* samples made so far */
static uint64_t s_played; /* samples the speaker played since the last check */
static int s_volume = -1;

static uint32_t now32(void)
{
    return (uint32_t)hal_time_ms();
}

static void hw_send(void *ctx, const uint8_t *data, int len)
{
    (void)ctx;
    if (s_drop > 0) {
        s_drop--;
        return;
    }
    sim_link_feed(PDA_FEAT_MICROPHONE, data, len);
}

/* A voice-like sound: a tone that rises and falls, louder and softer four times a
 * second, at the level the script set. */
static int hw_mic(void *ctx, int16_t *pcm, int n)
{
    (void)ctx;
    for (int i = 0; i < n; i++, s_phase++) {
        double t = s_phase / (double)AUD_RATE;
        double env = 0.55 + 0.45 * sin(2 * PI * 4 * t);
        double f = 220 + 80 * sin(2 * PI * 0.5 * t);
        double v = s_level / 100.0 * 8000.0 * env * sin(2 * PI * f * t);
        if (s_tone > 0) { /* like a string: the octave and the twelfth above sound too */
            double a = 2 * PI * s_tone * t;
            v = s_level / 100.0 * 8000.0 * (0.6 * sin(a) + 0.3 * sin(2 * a) + 0.1 * sin(3 * a));
        }
        pcm[i] = (int16_t)lrint(v);
    }
    return n;
}

static void hw_speaker(void *ctx, const int16_t *pcm, int n, uint32_t rate)
{
    (void)ctx;
    (void)pcm;
    s_played += (uint64_t)n * AUD_RATE / (rate ? rate : AUD_RATE); /* in 16 kHz samples */
    s_volume = s_mod.volume;
}

static void hw_power(void *ctx, bool mic, bool amp)
{
    (void)ctx;
    LOG_D("audio", "module: microphone %s, amplifier %s", mic ? "on" : "off", amp ? "on" : "off");
}

void sim_audio_plugged(bool on, uint8_t caps, const char *name)
{
    s_in = on && caps;
    s_caps = caps;
    snprintf(s_name, sizeof(s_name), "%s", name ? name : "");
    s_drop = 0;
    s_played = 0;
    s_volume = -1;
    audmod_hw_t hw = {hw_send, hw_mic, hw_speaker, hw_power, NULL};
    audmod_init(&s_mod, &hw, caps, s_name, "sim 1.0");
}

bool sim_audio_on(void)
{
    return s_in && (s_caps & AUD_CAP_PLAY); /* only the audio module has its own UART */
}

void sim_audio_from_pda(const uint8_t *data, int len)
{
    if (s_in) {
        audmod_rx(&s_mod, data, len, now32());
    }
}

bool sim_audio_frame(uint8_t type, const uint8_t *p, int len)
{
    return s_in && audmod_frame(&s_mod, type, p, len, now32());
}

void sim_audio_power_off(void)
{
    if (s_in) {
        audmod_reset(&s_mod);
    }
}

int32_t sim_audio_due_ms(void)
{
    return s_in ? audmod_next_ms(&s_mod, now32()) : -1;
}

void sim_audio_tick(void)
{
    if (s_in) {
        audmod_tick(&s_mod, now32());
    }
}

bool sim_audio_command(int argc, char **argv, const char **why)
{
    static char msg[96];
    *why = msg;
    if ((argc == 2 || argc == 3) && !strcmp(argv[0], "tone")) {
        s_tone = atoi(argv[1]) + (argc == 3 ? atoi(argv[2]) / 10.0 : 0);
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "level")) {
        s_level = atoi(argv[1]);
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "drop")) {
        s_drop = atoi(argv[1]);
        return true;
    }
    if (argc == 3 && !strcmp(argv[0], "played")) {
        long ms = (long)(s_played * 1000 / AUD_RATE);
        s_played = 0;
        if (ms < atol(argv[1]) || ms > atol(argv[2])) {
            snprintf(msg, sizeof(msg), "audio played: %ld ms, not %s..%s", ms, argv[1], argv[2]);
            return false;
        }
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "volume")) {
        if (s_volume != atoi(argv[1])) {
            snprintf(msg, sizeof(msg), "audio volume: the speaker is at %d", s_volume);
            return false;
        }
        return true;
    }
    snprintf(msg, sizeof(msg), "audio: unknown command '%s'", argc ? argv[0] : "");
    return false;
}
