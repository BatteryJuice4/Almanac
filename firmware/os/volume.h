/*
 * volume.h — the device's volumes (user, 2026-12-29), as on Android: media (music, the
 * radio, Voice Memo, card apps' sound and games' beeps), notifications (messages, reminders,
 * key ticks), calls (the voice in a call), ring (a call coming in) and alarms (the Clock,
 * timers, Date Book). 0..100 each. At 0 the alerts of that kind only vibrate (os/sounds.h);
 * media at 0 is silent.
 *
 * The side buttons change the one that matters now (vol_active): a call's during a call, the
 * ring while one comes in, the alarm's while one rings, media while something plays, else
 * notifications; the bar (ui/volbar.h) shows it.
 *
 * Media is kept for each output (user, 2026-12-29): the speaker, the jack, the audio module
 * and each Bluetooth device by its address ("vol.out.speaker", "vol.out.jack",
 * "vol.out.module", "vol.out.bt<address>"); when the output changes, the one left keeps the
 * level and the one now in use gets its own back ("vol.out" names whose "voice.volume" is).
 * The first time, headphones and Bluetooth start at 40 at most (ears), the rest as they are.
 *
 * Settings: "voice.volume" (media, as before), "sound.vol_notify", "sound.vol_ring",
 * "sound.vol_alarm", and the call's own "call.volume" (0..CALL_VOL_MAX, os/call.h).
 */
#ifndef PDA_OS_VOLUME_H
#define PDA_OS_VOLUME_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { VOL_MEDIA, VOL_NOTIFY, VOL_CALL, VOL_RING, VOL_ALARM, VOL_KINDS } vol_kind_t;

int vol_get(vol_kind_t k);
/* Sets it (0..100), saved at once, and puts it to use: what plays, what rings. */
void vol_set(vol_kind_t k, int v);
/* One step up (dir > 0) or down; the new level. */
int vol_step(vol_kind_t k, int dir);
vol_kind_t vol_active(void);
/* The kinds this device has, in the order shown (calls and ring only with a phone part). */
int vol_kinds(vol_kind_t *out, int cap);
const char *vol_name(vol_kind_t k); /* English: tr() it */
/* A volume key (KEY_VOL_UP or _DOWN): the one that matters now a step, and the bar if
 * show (the screen is on). True: it was one. */
bool vol_key(uint16_t code, bool show);
/* os/aout.c: the output in use changed (or at start); a Bluetooth device was forgotten. */
void vol_output_changed(void);
void vol_output_forget(const uint8_t addr[6]);

#endif
