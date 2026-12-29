/*
 * volume.c — the device's volumes (volume.h).
 */
#include "os/volume.h"

#include "hal.h"
#include "os/aout.h"
#include "os/call.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/media.h"
#include "os/part.h"
#include "os/radio.h"
#include "os/sounds.h"
#include "pda.h"
#include "ui/volbar.h"

#define TAG  "volume"
#define STEP 10

static const char *const k_key[VOL_KINDS] = {"voice.volume", "sound.vol_notify", NULL,
                                             "sound.vol_ring", "sound.vol_alarm"};
static const int8_t k_first[VOL_KINDS] = {70, 70, 0, 80, 90};

static int clamp(int v)
{
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

int vol_get(vol_kind_t k)
{
    if (k == VOL_CALL) {
        return (call_volume() * 100 + CALL_VOL_MAX / 2) / CALL_VOL_MAX;
    }
    return k < VOL_KINDS ? clamp((int)cfg_get_int(k_key[k], k_first[k])) : 0;
}

void vol_set(vol_kind_t k, int v)
{
    v = clamp(v);
    if (k >= VOL_KINDS || v == vol_get(k)) {
        return;
    }
    if (k == VOL_CALL) {
        call_set_volume((v * CALL_VOL_MAX + 50) / 100);
        return;
    }
    cfg_set_int(k_key[k], v);
    if (k == VOL_MEDIA) {
        media_volume_changed();
    }
    if (k == VOL_MEDIA || k == VOL_ALARM) {
        radio_volume_changed(); /* also the radio an alarm woke to */
    }
    snd_volume_changed(k); /* what rings now, louder or softer */
}

int vol_step(vol_kind_t k, int dir)
{
    int step = k == VOL_CALL ? 100 / CALL_VOL_MAX : STEP;
    int v = vol_get(k);
    v = dir > 0 ? (v / step + 1) * step : ((v + step - 1) / step - 1) * step;
    vol_set(k, v);
    return vol_get(k);
}

vol_kind_t vol_active(void)
{
    if (call_ringing()) {
        return VOL_RING;
    }
    if (call_busy()) {
        return VOL_CALL;
    }
    int r = snd_ringing_kind();
    if (r == VOL_ALARM || r == VOL_RING) {
        return (vol_kind_t)r;
    }
    if (media_playing() || radio_playing() || aout_busy()) {
        return VOL_MEDIA;
    }
    return VOL_NOTIFY;
}

int vol_kinds(vol_kind_t *out, int cap)
{
    static const vol_kind_t k_order[] = {VOL_MEDIA, VOL_NOTIFY, VOL_ALARM, VOL_RING, VOL_CALL};
    bool phone = part_src(PDA_FEAT_CELLULAR) != 0;
    int n = 0;
    for (int i = 0; i < (int)(sizeof(k_order) / sizeof(k_order[0])) && n < cap; i++) {
        if (phone || (k_order[i] != VOL_RING && k_order[i] != VOL_CALL)) {
            out[n++] = k_order[i];
        }
    }
    return n;
}

const char *vol_name(vol_kind_t k)
{
    static const char *const k_name[VOL_KINDS] = {"Media", "Notifications", "Calls", "Ring",
                                                  "Alarms"};
    return k < VOL_KINDS ? k_name[k] : "";
}

bool vol_key(uint16_t code, bool show)
{
    if (code != KEY_VOL_UP && code != KEY_VOL_DOWN) {
        return false;
    }
    vol_kind_t k = vol_active();
    int v = vol_step(k, code == KEY_VOL_UP ? 1 : -1);
    LOG_I(TAG, "%s: %d", vol_name(k), v);
    if (show) {
        volbar_show(k);
    }
    return true;
}
