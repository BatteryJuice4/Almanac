/*
 * aout.c — where sound plays (aout.h, docs/audio-out.md).
 */
#include "os/aout.h"

#include <stdio.h>
#include <string.h>

#include "os/alertwav.h"
#include "os/audio.h"
#include "os/media.h"
#include "os/speech.h"
#include "os/cfg.h"
#include "os/part.h"
#include "os/volume.h"
#include "os/tr.h"

#define TAG "aout"

static uint8_t s_order[AOUT_KINDS]; /* there now, newest first */
static int s_n;
static int s_pick;   /* AOUT_NONE: the newest */
static int s_cur;    /* what aout_current() said last (to see it change) */
static int s_active; /* the output aout_start() started, AOUT_NONE if none */
static char s_bt_name[HAL_BT_NAME_MAX + 1];

/* ---- What is there ---------------------------------------------------------------------- */

static bool module_there(void)
{
    return part_src(PDA_FEAT_SPEAKER) != PDA_HERE_NO;
}

static bool bt_there(void)
{
    return hal_bt_audio_state() >= HAL_BT_AUDIO_CONNECTED;
}

static int find(int kind)
{
    for (int i = 0; i < s_n; i++) {
        if (s_order[i] == kind) {
            return i;
        }
    }
    return -1;
}

static void drop(int kind)
{
    int i = find(kind);
    if (i < 0) {
        return;
    }
    memmove(s_order + i, s_order + i + 1, (size_t)(s_n - i - 1));
    s_n--;
}

static void add_newest(int kind)
{
    drop(kind);
    memmove(s_order + 1, s_order, (size_t)s_n);
    s_order[0] = (uint8_t)kind;
    s_n++;
}

int aout_current(void)
{
    if (s_pick != AOUT_NONE && find(s_pick) >= 0) {
        return s_pick;
    }
    return s_n ? s_order[0] : AOUT_NONE;
}

bool aout_there(int kind)
{
    return find(kind) >= 0;
}

int aout_list(int *out, int cap)
{
    int n = s_n < cap ? s_n : cap;
    for (int i = 0; i < n; i++) {
        out[i] = s_order[i];
    }
    return n;
}

bool aout_picked(void)
{
    return s_pick != AOUT_NONE && find(s_pick) >= 0;
}

const char *aout_name(int kind)
{
    switch (kind) {
    case AOUT_MODULE: {
        const char *p = part_provider(PDA_FEAT_SPEAKER);
        return p && p[0] ? p : tr("Audio module");
    }
    case AOUT_SPEAKER:
        return tr("Speaker");
    case AOUT_HEADPHONES:
        return tr("Headphones");
    case AOUT_BLUETOOTH:
        return s_bt_name[0] ? s_bt_name : tr("Bluetooth headphones");
    default:
        return tr("None");
    }
}

int aout_src(void)
{
    int src = part_src(PDA_FEAT_SPEAKER);
    if (src != PDA_HERE_NO) {
        return src;
    }
    return s_n ? PDA_HERE_BUILTIN : PDA_HERE_NO;
}

/* After any change: a new output in use stops what plays, and screens hear of it. */
static void changed(int src_before)
{
    int now = aout_current();
    if (now != s_cur) {
        LOG_I(TAG, "sound now goes to %s", aout_name(now));
        s_cur = now;
        vol_output_changed(); /* its own media volume (os/volume.h) */
        audio_output_moved();
        media_output_moved();
        alertwav_output_moved();
    }
    evt_post_ctl(EVT_AOUT, AOUT_EV_CHANGED, now);
    if (aout_src() != src_before && part_src(PDA_FEAT_SPEAKER) == PDA_HERE_NO) {
        evt_post_ctl(EVT_FEATURE, PDA_FEAT_SPEAKER, aout_src()); /* part.c did not say */
    }
}

static void came(int kind)
{
    if (find(kind) == 0) {
        return;
    }
    int src = aout_src();
    add_newest(kind);
    s_pick = AOUT_NONE; /* the newest wins again */
    changed(src);
}

static void went(int kind)
{
    if (find(kind) < 0) {
        return;
    }
    int src = aout_src();
    drop(kind);
    s_pick = AOUT_NONE;
    changed(src);
}

void aout_pick(int kind)
{
    s_pick = kind != AOUT_NONE && find(kind) >= 0 ? kind : AOUT_NONE;
    changed(aout_src());
}

static void bt_name_now(void)
{
    hal_bt_dev_t d[1];
    s_bt_name[0] = '\0';
    if (aout_bt_list(d, 1) == 1) {
        snprintf(s_bt_name, sizeof(s_bt_name), "%s", d[0].name);
    }
}

void aout_init(void)
{
    s_n = 0;
    s_pick = AOUT_NONE;
    s_active = AOUT_NONE;
    bt_name_now();
    /* Oldest first: the speaker that is always there, then what was plugged in. */
    if (hal_aout_caps() & HAL_AOUT_SPEAKER) {
        add_newest(AOUT_SPEAKER);
    }
    if (module_there()) {
        add_newest(AOUT_MODULE);
    }
    if ((hal_aout_caps() & HAL_AOUT_JACK) && hal_aout_jack_in()) {
        add_newest(AOUT_HEADPHONES);
    }
    if (bt_there()) {
        add_newest(AOUT_BLUETOOTH);
    }
    s_cur = aout_current();
    vol_output_changed(); /* the media volume of the output there now */
}

bool aout_handle(const evt_t *e)
{
    switch (e->type) {
    case EVT_AOUT:
        if (e->ctl.id == HAL_AOUT_EV_JACK) {
            if (e->ctl.value) {
                came(AOUT_HEADPHONES);
            } else {
                went(AOUT_HEADPHONES);
            }
        } else if (e->ctl.id == HAL_AOUT_EV_ROOM) {
            audio_output_room();
            media_output_room();
            alertwav_output_room();
            speech_output_room();
        } else if (e->ctl.id == HAL_AOUT_EV_KEY && !media_output_key(e->ctl.value)) {
            audio_output_key(e->ctl.value);
        }
        return false; /* the app may want it too (Sounds' page redraws) */
    case EVT_BT:
        switch (e->ctl.id) {
        case HAL_BT_EV_AUDIO:
            bt_name_now();
            if (bt_there()) {
                came(AOUT_BLUETOOTH);
            } else {
                went(AOUT_BLUETOOTH);
            }
            return false;
        case HAL_BT_EV_STATE:
            if (!bt_there()) {
                went(AOUT_BLUETOOTH);
            }
            return false;
        case HAL_BT_EV_AUDIO_ROOM:
            audio_output_room();
            media_output_room();
            alertwav_output_room();
            speech_output_room();
            return true;
        case HAL_BT_EV_AUDIO_KEY:
            if (!media_output_key(e->ctl.value)) {
                audio_output_key(e->ctl.value);
            }
            return true;
        default:
            return false;
        }
    case EVT_FEATURE:
        if (e->ctl.id == PDA_FEAT_SPEAKER) {
            if (module_there()) {
                came(AOUT_MODULE);
            } else {
                went(AOUT_MODULE);
            }
        }
        return false;
    default:
        return false;
    }
}

/* ---- Playing on the built-in outputs and Bluetooth ------------------------------------- */

bool aout_start(void)
{
    aout_stop();
    int k = aout_current();
    if (k == AOUT_SPEAKER || k == AOUT_HEADPHONES) {
        hal_tones_free(); /* an alert on the speaker lets the codec go first */
    }
    bool ok = k == AOUT_SPEAKER      ? hal_aout_start(HAL_AOUT_SPEAKER)
              : k == AOUT_HEADPHONES ? hal_aout_start(HAL_AOUT_JACK)
              : k == AOUT_BLUETOOTH  ? hal_bt_audio_start()
                                     : false;
    s_active = ok ? k : AOUT_NONE;
    return ok;
}

int aout_room(void)
{
    return s_active == AOUT_NONE        ? 0
           : s_active == AOUT_BLUETOOTH ? hal_bt_audio_room()
                                        : hal_aout_room();
}

int aout_write(const int16_t *lr, int frames)
{
    return s_active == AOUT_NONE        ? 0
           : s_active == AOUT_BLUETOOTH ? hal_bt_audio_write(lr, frames)
                                        : hal_aout_write(lr, frames);
}

uint32_t aout_played(void)
{
    return s_active == AOUT_NONE        ? 0
           : s_active == AOUT_BLUETOOTH ? hal_bt_audio_played()
                                        : hal_aout_played();
}

void aout_volume(int volume)
{
    if (s_active == AOUT_BLUETOOTH) {
        hal_bt_audio_volume(volume);
    } else if (s_active != AOUT_NONE) {
        hal_aout_volume(volume);
    }
}

bool aout_busy(void)
{
    return s_active == AOUT_SPEAKER || s_active == AOUT_HEADPHONES; /* the codec; not Bluetooth */
}

void aout_interrupt(void)
{
    audio_output_moved();
    media_output_moved();
    alertwav_output_moved();
    speech_output_moved();
    aout_stop(); /* whoever had it: the codec is the alert's now */
}

void aout_stop(void)
{
    if (s_active == AOUT_BLUETOOTH) {
        hal_bt_audio_stop();
    } else if (s_active != AOUT_NONE) {
        hal_aout_stop();
    }
    s_active = AOUT_NONE;
}

/* ---- Bluetooth headphones remembered ---------------------------------------------------- */

static bool bt_load(int i, hal_bt_dev_t *out)
{
    char k[24];
    snprintf(k, sizeof(k), "bt.audio%d", i + 1);
    const char *v = cfg_get_str(k, "");
    unsigned a[6], type;
    int used = 0;
    memset(out, 0, sizeof(*out));
    if (sscanf(v, "%2x:%2x:%2x:%2x:%2x:%2x %u %n", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &type,
               &used) != 7 ||
        used == 0) {
        return false;
    }
    for (int j = 0; j < 6; j++) {
        out->addr[j] = (uint8_t)a[j];
    }
    out->addr_type = (uint8_t)type;
    out->audio = true;
    out->rssi = -127;
    snprintf(out->name, sizeof(out->name), "%s", v + used);
    return true;
}

int aout_bt_list(hal_bt_dev_t *out, int cap)
{
    int n = 0;
    for (int i = 0; i < AOUT_BT_MAX && n < cap; i++) {
        if (bt_load(i, &out[n])) {
            n++;
        }
    }
    return n;
}

static void bt_save(const hal_bt_dev_t *d, int n)
{
    for (int i = 0; i < AOUT_BT_MAX; i++) {
        char k[24], v[64]; /* cut to CFG_STR_MAX by the settings store */
        snprintf(k, sizeof(k), "bt.audio%d", i + 1);
        v[0] = '\0';
        if (i < n) {
            const uint8_t *a = d[i].addr;
            snprintf(v, sizeof(v), "%02x:%02x:%02x:%02x:%02x:%02x %u %s", a[0], a[1], a[2], a[3],
                     a[4], a[5], d[i].addr_type, d[i].name[0] ? d[i].name : "Headphones");
        }
        v[CFG_STR_MAX - 1] = '\0';
        cfg_set_str(k, v);
    }
    cfg_save();
}

/* The list with dev first (added if new, the oldest let go when full). */
static void bt_first(const hal_bt_dev_t *dev)
{
    hal_bt_dev_t d[AOUT_BT_MAX + 1];
    int n = aout_bt_list(d + 1, AOUT_BT_MAX), m = 1;
    d[0] = *dev;
    for (int i = 1; i <= n; i++) {
        if (memcmp(d[i].addr, dev->addr, 6) != 0 && m < AOUT_BT_MAX) {
            d[m++] = d[i];
        }
    }
    bt_save(d, m);
    bt_name_now();
}

void aout_bt_paired(const hal_bt_dev_t *dev)
{
    bt_first(dev);
    LOG_I(TAG, "headphones \"%s\" paired", dev->name);
    hal_bt_audio_use(dev);
}

void aout_bt_use(const hal_bt_dev_t *dev)
{
    bt_first(dev);
    hal_bt_audio_use(dev);
}

void aout_bt_forget(const hal_bt_dev_t *dev)
{
    hal_bt_dev_t d[AOUT_BT_MAX];
    int n = aout_bt_list(d, AOUT_BT_MAX), m = 0;
    bool was_first = n && !memcmp(d[0].addr, dev->addr, 6);
    for (int i = 0; i < n; i++) {
        if (memcmp(d[i].addr, dev->addr, 6) != 0) {
            d[m++] = d[i];
        }
    }
    hal_bt_audio_forget(dev);
    vol_output_forget(dev->addr); /* its media volume too */
    bt_save(d, m);
    bt_name_now();
    if (was_first) {
        hal_bt_audio_use(m ? &d[0] : NULL);
    }
    LOG_I(TAG, "headphones \"%s\" forgotten", dev->name);
}

void aout_bt_init(void)
{
    hal_bt_dev_t d[1];
    if (aout_bt_list(d, 1) == 1) {
        hal_bt_audio_use(&d[0]);
    }
}
