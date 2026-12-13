/* test_sounds.c — os/sounds.c: what plays for each choice, quiet hours, ringing. */
#include "hal.h"
#include "os/cfg.h"
#include "os/part.h"
#include "os/sounds.h"
#include "os/tz.h"
#include "pda.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

extern hal_tone_t g_fake_tones[HAL_TONES_MAX];
extern int g_fake_tones_n, g_fake_tones_times;

static int last(int want_how)
{
    int how, w = snd_last(&how);
    CHECK_EQ(how, want_how);
    return w;
}

static void at(int h, int m)
{
    g_fake_rtc = (1767225600LL + h * 3600 + m * 60); /* 2026-01-01, UTC */
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    cfg_load();
    part_init();
    at(12, 0);
    CHECK_EQ(snd_have(), SND_SOUND | SND_SHAKE);
    CHECK_EQ(snd_mode(), SND_SOUND | SND_SHAKE); /* both at first; no ticks */

    snd_play(PDA_SOUND_MESSAGE);
    CHECK_EQ(last(SND_SOUND | SND_SHAKE), PDA_SOUND_MESSAGE);
    CHECK(g_fake_tones_n == 3 && g_fake_tones_times == 1);
    CHECK(g_fake_tones[0].hz && g_fake_tones[0].shake);
    snd_stop();
    CHECK_EQ(g_fake_tones_n, 0);

    snd_set_mode(SND_SHAKE);
    snd_play(PDA_SOUND_MESSAGE);
    CHECK_EQ(last(SND_SHAKE), PDA_SOUND_MESSAGE);
    CHECK(!g_fake_tones[0].hz && g_fake_tones[0].shake);
    snd_stop();
    snd_beep(1000, 50); /* a tone is nothing to feel */
    CHECK_EQ(last(0), 0);

    snd_set_mode(SND_SOUND);
    snd_beep(1000, 5000);
    CHECK_EQ(last(SND_SOUND), -1);
    CHECK(g_fake_tones[0].hz == 1000 && g_fake_tones[0].ms == 2000); /* two seconds at most */
    snd_stop();
    snd_beep(0, 50);
    snd_beep(500, -1);
    CHECK_EQ(last(0), 0);

    /* Ticks: only when wanted, never over another sound. */
    snd_key();
    CHECK_EQ(last(0), 0);
    snd_set_keys(true);
    snd_key();
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_KEY);
    snd_play(PDA_SOUND_MESSAGE);
    snd_key();
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_MESSAGE);
    snd_stop();

    /* An alarm: nothing cuts it short but a tap. */
    snd_play(PDA_SOUND_ALARM);
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_ALARM);
    CHECK(g_fake_tones_times > 50);
    snd_play(PDA_SOUND_MESSAGE);
    snd_beep(1000, 50);
    CHECK_EQ(last(0), 0);
    evt_t e = {.type = EVT_PEN_MOVE};
    snd_handle(&e);
    CHECK(g_fake_tones_n > 0);
    e.type = EVT_PEN_DOWN;
    snd_handle(&e);
    CHECK_EQ(g_fake_tones_n, 0);

    /* Quiet hours across midnight: alarms only. */
    snd_set_quiet(true, 22 * 60, 7 * 60);
    at(21, 59);
    CHECK(!snd_quiet_now());
    at(22, 0);
    CHECK(snd_quiet_now());
    at(6, 59);
    CHECK(snd_quiet_now());
    snd_play(PDA_SOUND_MESSAGE);
    snd_key();
    snd_beep(1000, 50);
    CHECK_EQ(last(0), 0);
    snd_play(PDA_SOUND_ALARM);
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_ALARM);
    snd_stop();
    snd_try(PDA_SOUND_MESSAGE); /* Settings plays the choice all the same */
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_MESSAGE);
    snd_stop();
    at(7, 0);
    CHECK(!snd_quiet_now());
    snd_set_quiet(true, 9 * 60, 17 * 60); /* within a day */
    at(8, 59);
    CHECK(!snd_quiet_now());
    at(12, 0);
    CHECK(snd_quiet_now());
    snd_set_quiet(true, 60, 60); /* from and to the same: none */
    CHECK(!snd_quiet_now());
    snd_set_quiet(false, 0, 1439);
    CHECK(!snd_quiet_now());

    /* Do Not Disturb: nothing, alarms too, and what rings stops; the choices stay. */
    snd_play(PDA_SOUND_ALARM);
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_ALARM);
    CHECK(!snd_dnd());
    snd_set_dnd(true);
    CHECK(snd_dnd());
    CHECK_EQ(g_fake_tones_n, 0);
    snd_play(PDA_SOUND_ALARM);
    snd_play(PDA_SOUND_MESSAGE);
    snd_try(PDA_SOUND_MESSAGE);
    snd_key();
    snd_beep(1000, 50);
    CHECK_EQ(last(0), 0);
    CHECK_EQ(snd_mode(), SND_SOUND);
    snd_set_dnd(false);
    snd_play(PDA_SOUND_MESSAGE);
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_MESSAGE);
    snd_stop();

    snd_set_mode(0);
    snd_play(PDA_SOUND_ALARM);
    CHECK_EQ(last(0), 0);
    TEST_MAIN_END();
}
