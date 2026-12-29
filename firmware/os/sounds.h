/*
 * sounds.h — what the device says with its buzzer or speaker and its vibration motor: a few
 * patterns (pda.h PDA_SOUND_*), and the user's choice of sound, vibration, both or neither
 * (Settings > Sounds).
 *
 * The sound is a buzzer's or the built-in speaker's (hal_tone_outs(), docs/audio-out.md
 * "Alerts on the speaker"): "sound.out" (HAL_TONE_BUZZER or HAL_TONE_SPEAKER) is the user's
 * choice, offered only on a device with both; the buzzer at first. On the speaker, an alarm or
 * a call stops what an app plays; a message, a beep or a tick is not heard over it.
 *
 * Settings: "sound.mode" (SND_SOUND | SND_SHAKE, both at first), "sound.keys" (a tick for
 * each tap on a button or key, off at first), "sound.quiet" with "sound.quiet_from" and
 * "sound.quiet_to" (minutes of the day): quiet hours, when only alarms are heard, as those
 * were set on purpose.
 *
 * "sound.dnd": Do Not Disturb, the quick switch (the launcher's bell, the silkscreen's mark):
 * nothing at all is heard or felt, alarms too, until the user turns it off again. The choices
 * above stay as they are.
 *
 * An alarm repeats until snd_stop(), a tap or a button, or SND_ALARM_MS.
 */
#ifndef PDA_OS_SOUNDS_H
#define PDA_OS_SOUNDS_H

#include <stdbool.h>

#include "os/evt.h"

enum { SND_SOUND = 1, SND_SHAKE = 2 };
#define SND_ALARM_MS 85000

/* What the device has, and what of it the user wants: SND_* bits. */
int snd_have(void);
/* Where the sound comes from: HAL_TONE_* bits of what the device has; the one in use. */
int snd_outs(void);
int snd_out(void);
void snd_set_out(int where);
int snd_mode(void);
void snd_set_mode(int mode);
bool snd_keys(void);
void snd_set_keys(bool on);
/* Quiet hours; false: none. Minutes of the day, local time; from may be after to. */
bool snd_quiet(int *from, int *to);
void snd_set_quiet(bool on, int from, int to);
bool snd_quiet_now(void);
/* Do Not Disturb: saved at once; turning it on stops what plays, and posts EVT_NOTIFY so
 * that the marks on the screen follow. */
bool snd_dnd(void);
void snd_set_dnd(bool on);

void snd_play(int what); /* PDA_SOUND_*; PDA_SOUND_NONE stops */
void snd_try(int what);  /* the same even in quiet hours: the user is choosing */
void snd_key(void);      /* a button or key was tapped */
void snd_beep(int hz, int ms); /* pda_beep: one tone, with sound on only */
void snd_stop(void);
/* Somebody is calling: rings until it is turned off (os/call.h). Quiet in quiet hours and with Do Not
 * Disturb; any key silences it. */
void snd_ring(bool on);
/* The same, with the caller's ringtone (os/alertsnd.h: the contact's, or the system's). */
void snd_ring_from(const char *number);
/* A notification of the app (os/alertsnd.h): the user's sound for it, else asked (a name of
 * the app's sounds, "none", or NULL for its default), else the app's own, else the system's.
 * Quiet while something rings, in quiet hours, with Do Not Disturb. */
void snd_notify(const char *app, const char *asked);
/* A text from number for the app (Messages): the contact's text tone, else as snd_notify. */
void snd_text(const char *app, const char *number);
/* Plays a named sound once as the user chooses one (even in quiet hours). kind: ALERTSND_*. */
void snd_try_sound(const char *app, const char *spec, int kind);
/* An alarm with its sound (os/alertsnd.h spec; "" = the system's alarm sound): as
 * snd_play(PDA_SOUND_ALARM), heard in quiet hours too. */
void snd_alarm(const char *spec);
/* For tests: the spec of the last named sound played ("system" as the one it is; "" none yet). */
const char *snd_last_sound(void);
/* Waits for a short sound to end (before turning off). */
void snd_finish(void);

void snd_handle(const evt_t *e); /* every event: the first tap silences an alarm */

/* For tests: the last sound that was heard or felt, and how (SND_* bits); then forgets. */
int snd_last(int *how);

#endif /* PDA_OS_SOUNDS_H */
