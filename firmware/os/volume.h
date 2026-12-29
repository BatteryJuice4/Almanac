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

#endif
