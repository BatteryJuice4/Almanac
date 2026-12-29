/* test_sounds.c — os/sounds.c: what plays for each choice, Do Not Disturb and its schedule
 * with each app's choice, muted, ringing. */
#include "hal.h"
#include "os/alertsnd.h"
#include "os/cfg.h"
#include "os/part.h"
#include "os/sounds.h"
#include "os/tz.h"
#include "os/volume.h"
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
    snd_beep("", 1000, 50); /* a tone is nothing to feel */
    CHECK_EQ(last(0), 0);

    snd_set_mode(SND_SOUND);
    snd_beep("", 1000, 5000);
    CHECK_EQ(last(SND_SOUND), -1);
    CHECK(g_fake_tones[0].hz == 1000 && g_fake_tones[0].ms == 2000); /* two seconds at most */
    snd_stop();
    snd_beep("", 0, 50);
    snd_beep("", 500, -1);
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
    snd_beep("", 1000, 50);
    CHECK_EQ(last(0), 0);
    evt_t e = {.type = EVT_PEN_MOVE};
    snd_handle(&e);
    CHECK(g_fake_tones_n > 0);
    e.type = EVT_PEN_DOWN;
    snd_handle(&e);
    CHECK_EQ(g_fake_tones_n, 0);

    /* Do Not Disturb's schedule (once quiet hours) across midnight. */
    snd_set_quiet(true, 22 * 60, 7 * 60);
    at(21, 59);
    CHECK(!snd_quiet_now());
    at(22, 0);
    CHECK(snd_quiet_now());
    at(6, 59);
    CHECK(snd_quiet_now());
    snd_play(PDA_SOUND_MESSAGE);
    snd_key();
    snd_beep("", 1000, 50);
    CHECK_EQ(last(0), 0);
    snd_play(PDA_SOUND_ALARM); /* the system's own: silent */
    CHECK_EQ(last(0), 0);
    snd_alarm("clock", ""); /* the Clock vibrates at first, also with Sound chosen */
    CHECK_EQ(last(SND_SHAKE), PDA_SOUND_ALARM);
    CHECK(g_fake_tones_n > 0 && !g_fake_tones[0].hz && g_fake_tones[0].shake);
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

    /* Do Not Disturb: what rings stops; each app as the user chose (2026-12-29): at first
     * silent, the Clock vibrating; the choices stay. */
    snd_play(PDA_SOUND_ALARM);
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_ALARM);
    CHECK(!snd_dnd());
    snd_set_dnd(true);
    CHECK(snd_dnd() && snd_dnd_now());
    CHECK_EQ(g_fake_tones_n, 0);
    snd_play(PDA_SOUND_ALARM);
    snd_play(PDA_SOUND_MESSAGE);
    snd_notify("mail", NULL);
    snd_alarm("datebook", "");
    snd_key();
    snd_beep("", 1000, 50);
    CHECK_EQ(last(0), 0);
    CHECK_EQ(snd_allowed("clock", VOL_ALARM), SND_SHAKE);
    snd_alarm("clock", "rise");
    CHECK_EQ(last(SND_SHAKE), PDA_SOUND_ALARM);
    snd_stop();
    alertsnd_set_dnd("weather", ALERTSND_DND_SOUND); /* a forecast still heard */
    snd_notify("weather", NULL);
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_MESSAGE);
    snd_stop();
    snd_beep("weather", 1000, 50);
    CHECK_EQ(last(SND_SOUND), -1);
    snd_stop();
    alertsnd_set_dnd("clock", ALERTSND_DND_SILENT);
    snd_alarm("clock", "");
    CHECK_EQ(last(0), 0);
    alertsnd_set_dnd("clock", ALERTSND_DND_VIBRATE); /* its first choice: left out of the file */
    CHECK_EQ(alertsnd_dnd("clock"), ALERTSND_DND_VIBRATE);
    CHECK_EQ(alertsnd_dnd("weather"), ALERTSND_DND_SOUND);
    CHECK_EQ(alertsnd_dnd("mail"), ALERTSND_DND_SILENT);
    CHECK_EQ(alertsnd_dnd(""), ALERTSND_DND_SILENT);
    snd_try(PDA_SOUND_MESSAGE); /* nothing, as before */
    CHECK_EQ(last(0), 0);
    CHECK_EQ(snd_mode(), SND_SOUND);
    snd_set_dnd(false);
    CHECK(!snd_dnd_now());
    snd_play(PDA_SOUND_MESSAGE);
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_MESSAGE);
    snd_stop();

    /* The volumes (os/volume.h): their first levels, steps, which one the keys change. */
    CHECK_EQ(vol_get(VOL_MEDIA), 70);
    CHECK_EQ(vol_get(VOL_NOTIFY), 70);
    CHECK_EQ(vol_get(VOL_RING), 80);
    CHECK_EQ(vol_get(VOL_ALARM), 90);
    CHECK_EQ(vol_get(VOL_CALL), 80); /* level 4 of 5 */
    CHECK_EQ(vol_step(VOL_NOTIFY, 1), 80);
    CHECK_EQ(vol_step(VOL_NOTIFY, -1), 70);
    CHECK_EQ(vol_step(VOL_CALL, 1), 100);
    CHECK_EQ(vol_step(VOL_CALL, 1), 100);
    CHECK_EQ(vol_step(VOL_CALL, -1), 80);
    vol_set(VOL_NOTIFY, 73);
    CHECK_EQ(vol_step(VOL_NOTIFY, -1), 70);
    CHECK_EQ(vol_active(), VOL_NOTIFY);
    snd_alarm("clock", "");
    CHECK_EQ(vol_active(), VOL_ALARM); /* while it rings */
    snd_stop();
    CHECK_EQ(vol_active(), VOL_NOTIFY);
    vol_kind_t kinds[VOL_KINDS];
    CHECK_EQ(vol_kinds(kinds, VOL_KINDS), 3); /* no phone part: media, notifications, alarms */
    CHECK(kinds[0] == VOL_MEDIA && kinds[1] == VOL_NOTIFY && kinds[2] == VOL_ALARM);

    /* Each volume at 0: its alerts vibrate only; a beep (media) is nothing. */
    vol_set(VOL_NOTIFY, 0);
    CHECK(snd_muted(VOL_NOTIFY) && !snd_muted(VOL_ALARM));
    snd_play(PDA_SOUND_MESSAGE);
    CHECK_EQ(last(SND_SHAKE), PDA_SOUND_MESSAGE);
    snd_stop();
    snd_alarm("clock", "rise"); /* the alarm volume is not 0 */
    CHECK_EQ(last(SND_SOUND), PDA_SOUND_ALARM);
    snd_stop();
    vol_set(VOL_ALARM, 0);
    snd_alarm("clock", "rise");
    CHECK_EQ(last(SND_SHAKE), PDA_SOUND_ALARM);
    snd_stop();
    snd_beep("", 1000, 50); /* media still 70 */
    CHECK_EQ(last(SND_SOUND), -1);
    snd_stop();
    vol_set(VOL_MEDIA, 0);
    snd_beep("", 1000, 50);
    CHECK_EQ(last(0), 0);
    snd_set_dnd(true); /* allowed to sound in Do Not Disturb, but muted */
    snd_notify("weather", NULL);
    CHECK_EQ(last(SND_SHAKE), PDA_SOUND_MESSAGE);
    snd_stop();
    snd_set_dnd(false);
    vol_set(VOL_NOTIFY, 70);
    vol_set(VOL_ALARM, 90);
    vol_set(VOL_MEDIA, 70);
    CHECK(!snd_muted(VOL_NOTIFY));

    /* "vibrate" vibrates, also with Sound chosen; "none" is nothing at all. */
    snd_alarm("clock", "vibrate");
    CHECK_EQ(last(SND_SHAKE), PDA_SOUND_ALARM);
    CHECK(!g_fake_tones[0].hz && g_fake_tones[0].shake && g_fake_tones_times > 20);
    snd_stop();
    snd_alarm("clock", "none");
    CHECK_EQ(last(0), 0);

    /* Quiet hours of before: their schedule lets the Clock and Date Book ring, once. */
    alertsnd_reset_dnd();
    cfg_set_bool("dnd.moved", false);
    snd_set_quiet(true, 22 * 60, 7 * 60);
    snd_init();
    CHECK_EQ(alertsnd_dnd("clock"), ALERTSND_DND_SOUND);
    CHECK_EQ(alertsnd_dnd("datebook"), ALERTSND_DND_SOUND);
    alertsnd_set_dnd("clock", ALERTSND_DND_VIBRATE);
    snd_init();
    CHECK_EQ(alertsnd_dnd("clock"), ALERTSND_DND_VIBRATE);
    snd_set_quiet(false, 22 * 60, 7 * 60);

    snd_set_mode(0);
    snd_play(PDA_SOUND_ALARM);
    snd_alarm("clock", "vibrate");
    CHECK_EQ(last(0), 0);
    TEST_MAIN_END();
}
