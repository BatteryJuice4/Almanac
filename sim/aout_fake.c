/*
 * aout_fake.c — the simulated sound outputs (docs/audio-out.md): a built-in codec with a speaker
 * and a headphone jack (hal_aout_*, only with `--builtin speaker` or `part builtin speaker`), and
 * Bluetooth headphones and a speaker that pair and connect (hal_bt_audio_*, hal_sim.c's radio).
 * Both take frames at the real rate of simulated time from a 200 ms buffer, as the codec's DMA
 * and the radio's sending would. With a window open the PC's speaker plays what they take
 * (sim.h's pcm); headless, nothing is heard.
 *
 * Script: `jack in|out`; `btaudio near|away|key play|pause|next|prev`; `aout is NAME [MS]`
 * (sim/script.c).
 */
#include "aout_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/aout.h"
#include "os/evt.h"
#include "sim.h"

#define BUF    9600 /* frames: 200 ms */
#define TICK   20   /* ms between steps while playing */

typedef struct {
    bool on;
    int fill;        /* frames waiting */
    uint32_t played; /* frames played since start */
    uint64_t at;     /* simulated time of the last step */
    int volume;
} sink_t;

/* ---- A sink: what the codec's DMA or the radio takes ---------------------------------- */

static void sink_start(sink_t *k)
{
    memset(k, 0, sizeof(*k));
    k->on = true;
    k->at = hal_time_ms();
    k->volume = 70;
}

/* Frames played since the last step; true if it now has room for more. */
static bool sink_step(sink_t *k, uint32_t *gone)
{
    *gone = 0;
    if (!k->on) {
        return false;
    }
    uint64_t now = hal_time_ms();
    uint64_t f = (now - k->at) * (HAL_AOUT_RATE / 1000);
    k->at = now;
    int before = k->fill;
    int n = f < (uint64_t)k->fill ? (int)f : k->fill;
    k->fill -= n;
    k->played += (uint32_t)n;
    *gone = (uint32_t)n;
    return n > 0 || before == 0;
}

static int sink_write(sink_t *k, int frames)
{
    if (!k->on) {
        return 0;
    }
    int room = BUF - k->fill;
    int n = frames < room ? frames : room;
    k->fill += n;
    return n;
}

/* ---- The built-in codec ------------------------------------------------------------------ */

static bool s_fitted, s_fitted_next;
static bool s_jack;
static int s_where;
static sink_t s_codec;
static uint32_t s_played_ms[AOUT_KINDS]; /* per output, all playing added up */
static uint32_t s_frac[AOUT_KINDS];

void sim_aout_fit(bool on)
{
    s_fitted_next = on;
}

void sim_aout_boot(void)
{
    s_fitted = s_fitted_next;
    memset(&s_codec, 0, sizeof(s_codec));
    s_where = 0;
}

bool sim_aout_fitted_next(void)
{
    return s_fitted_next;
}

int hal_aout_caps(void)
{
    return s_fitted ? HAL_AOUT_SPEAKER | HAL_AOUT_JACK : 0;
}

bool hal_aout_jack_in(void)
{
    return s_fitted && s_jack;
}

bool hal_aout_start(int where)
{
    if (!s_fitted || (where == HAL_AOUT_JACK && !s_jack)) {
        return false;
    }
    sink_start(&s_codec);
    s_where = where;
    LOG_I("aout", "codec on: %s", where == HAL_AOUT_JACK ? "headphones" : "speaker");
    return true;
}

int hal_aout_room(void)
{
    return s_codec.on ? BUF - s_codec.fill : 0;
}

/* What a sink took, on the PC's speaker (a window open). */
static int heard(sink_t *k, const int16_t *lr, int took)
{
    if (took > 0 && g_front && g_front->pcm) {
        g_front->pcm(lr, took, k->volume);
    }
    return took;
}

int hal_aout_write(const int16_t *lr, int frames)
{
    return heard(&s_codec, lr, sink_write(&s_codec, frames));
}

uint32_t hal_aout_played(void)
{
    return s_codec.played;
}

void hal_aout_volume(int volume)
{
    s_codec.volume = volume;
}

void hal_aout_stop(void)
{
    if (s_codec.on) {
        LOG_I("aout", "codec off");
    }
    s_codec.on = false;
    s_where = 0;
    if (g_front && g_front->pcm) {
        g_front->pcm(NULL, -1, 0); /* stopped: what was queued goes too */
    }
}

/* ---- Bluetooth headphones ---------------------------------------------------------------- */

static const hal_bt_dev_t s_bt_fake[] = {
    {.addr = {0x00, 0x1B, 0x66, 0xE4, 0x00, 0x01}, .audio = true, .rssi = -55,
     .name = "Sam's Earbuds"},
    {.addr = {0x00, 0x1B, 0x66, 0x5B, 0x00, 0x02}, .audio = true, .rssi = -71,
     .name = "Desk Speaker"},
};
#define BT_FAKES ((int)(sizeof(s_bt_fake) / sizeof(s_bt_fake[0])))

static bool s_paired[BT_FAKES];
static int s_use = -1; /* the one the OS uses */
static bool s_near = true;
static int s_bt_state = HAL_BT_AUDIO_NONE;
static sink_t s_bt;

static int fake_of(const hal_bt_dev_t *d)
{
    for (int i = 0; d && i < BT_FAKES; i++) {
        if (!memcmp(d->addr, s_bt_fake[i].addr, 6)) {
            return i;
        }
    }
    return -1;
}

static void bt_set(int st)
{
    if (st == s_bt_state) {
        return;
    }
    if (st < HAL_BT_AUDIO_PLAYING) {
        s_bt.on = false;
    }
    s_bt_state = st;
    LOG_I("bt", "headphones: %s",
          st == HAL_BT_AUDIO_PLAYING     ? "playing"
          : st == HAL_BT_AUDIO_CONNECTED ? "connected"
          : st == HAL_BT_AUDIO_WAITING   ? "waiting"
                                         : "none");
    evt_post_ctl(EVT_BT, HAL_BT_EV_AUDIO, st);
}

void sim_btaudio_update(void)
{
    int bt = hal_bt_state();
    bool on = bt != HAL_BT_OFF && bt != HAL_BT_STARTING;
    if (s_use < 0) {
        bt_set(HAL_BT_AUDIO_NONE);
    } else if (on && s_near && s_paired[s_use]) {
        if (s_bt_state < HAL_BT_AUDIO_CONNECTED) {
            bt_set(HAL_BT_AUDIO_CONNECTED);
        }
    } else {
        bt_set(HAL_BT_AUDIO_WAITING);
    }
}

int sim_btaudio_scan(hal_bt_dev_t *out, int cap)
{
    int n = 0;
    for (int i = 0; i < BT_FAKES && n < cap && s_near; i++) {
        out[n++] = s_bt_fake[i];
    }
    return n;
}

void hal_bt_audio_scan(void)
{
    sim_bt_scan_audio(); /* hal_sim.c: the list hal_bt_devices() gives, then HAL_BT_EV_SCAN */
}

void hal_bt_audio_pair(const hal_bt_dev_t *dev)
{
    int i = fake_of(dev);
    int r = hal_bt_state() != HAL_BT_READY && hal_bt_state() != HAL_BT_SCANNING ? HAL_BT_E_NO_RADIO
            : i < 0 || !s_near                                                   ? HAL_BT_E_NOT_FOUND
                                                                                 : HAL_BT_OK;
    if (r == HAL_BT_OK) {
        s_paired[i] = true;
        LOG_I("bt", "paired with %s", s_bt_fake[i].name);
    }
    evt_post_ctl(EVT_BT, HAL_BT_EV_AUDIO_PAIRED, r);
}

void hal_bt_audio_use(const hal_bt_dev_t *dev)
{
    int i = fake_of(dev);
    if (i != s_use) {
        bt_set(HAL_BT_AUDIO_NONE); /* the old one disconnects */
    }
    s_use = i;
    sim_btaudio_update();
}

void hal_bt_audio_forget(const hal_bt_dev_t *dev)
{
    int i = fake_of(dev);
    if (i >= 0) {
        s_paired[i] = false;
    }
    if (i >= 0 && i == s_use) {
        sim_btaudio_update();
    }
}

int hal_bt_audio_state(void)
{
    return s_bt_state;
}

bool hal_bt_audio_start(void)
{
    if (s_bt_state < HAL_BT_AUDIO_CONNECTED) {
        return false;
    }
    sink_start(&s_bt);
    bt_set(HAL_BT_AUDIO_PLAYING);
    return true;
}

int hal_bt_audio_room(void)
{
    return s_bt.on ? BUF - s_bt.fill : 0;
}

int hal_bt_audio_write(const int16_t *lr, int frames)
{
    return heard(&s_bt, lr, sink_write(&s_bt, frames));
}

uint32_t hal_bt_audio_played(void)
{
    return s_bt.played;
}

void hal_bt_audio_stop(void)
{
    if (s_bt.on && g_front && g_front->pcm) {
        g_front->pcm(NULL, -1, 0);
    }
    s_bt.on = false;
    if (s_bt_state == HAL_BT_AUDIO_PLAYING) {
        bt_set(HAL_BT_AUDIO_CONNECTED);
    }
}

void hal_bt_audio_volume(int volume)
{
    s_bt.volume = volume;
}

/* ---- Time --------------------------------------------------------------------------------- */

static void count(int kind, uint32_t frames)
{
    s_frac[kind] += frames;
    s_played_ms[kind] += s_frac[kind] / (HAL_AOUT_RATE / 1000);
    s_frac[kind] %= HAL_AOUT_RATE / 1000;
}

void sim_aout_tick(void)
{
    uint32_t gone;
    if (sink_step(&s_codec, &gone)) {
        count(s_where == HAL_AOUT_JACK ? AOUT_HEADPHONES : AOUT_SPEAKER, gone);
        evt_post_ctl(EVT_AOUT, HAL_AOUT_EV_ROOM, 0);
    }
    if (sink_step(&s_bt, &gone)) {
        count(AOUT_BLUETOOTH, gone);
        evt_post_ctl(EVT_BT, HAL_BT_EV_AUDIO_ROOM, 0);
    }
}

int32_t sim_aout_due_ms(void)
{
    return s_codec.on || s_bt.on ? TICK : -1;
}

/* ---- Script --------------------------------------------------------------------------------- */

static const char *const k_kinds[AOUT_KINDS] = {"none", "module", "speaker", "headphones",
                                                "bluetooth"};

bool sim_aout_command(int argc, char **argv, const char **why)
{
    static char msg[96];
    *why = msg;
    if (!strcmp(argv[0], "jack") && argc == 2) {
        bool in = !strcmp(argv[1], "in");
        if (!s_fitted) {
            snprintf(msg, sizeof(msg), "jack: no built-in speaker (--builtin speaker)");
            return false;
        }
        if (in != s_jack) {
            s_jack = in;
            if (!in && s_where == HAL_AOUT_JACK) {
                s_codec.on = false; /* the headphones' sound stops with them */
            }
            evt_post_ctl(EVT_AOUT, HAL_AOUT_EV_JACK, in);
        }
        return true;
    }
    if (!strcmp(argv[0], "btaudio") && argc >= 2) {
        if (!strcmp(argv[1], "near") || !strcmp(argv[1], "away")) {
            s_near = argv[1][0] == 'n';
            sim_btaudio_update();
            return true;
        }
        if (!strcmp(argv[1], "key") && argc == 3) {
            static const char *const keys[] = {"", "play", "pause", "next", "prev"};
            for (int k = 1; k < 5; k++) {
                if (!strcmp(argv[2], keys[k])) {
                    if (s_bt_state < HAL_BT_AUDIO_CONNECTED) {
                        snprintf(msg, sizeof(msg), "btaudio key: no headphones connected");
                        return false;
                    }
                    evt_post_ctl(EVT_BT, HAL_BT_EV_AUDIO_KEY, k);
                    return true;
                }
            }
        }
        snprintf(msg, sizeof(msg), "btaudio near|away|key play|pause|next|prev");
        return false;
    }
    if (!strcmp(argv[0], "aout") && argc >= 3 && !strcmp(argv[1], "is")) {
        int want = -1;
        for (int k = 0; k < AOUT_KINDS; k++) {
            if (!strcmp(argv[2], k_kinds[k])) {
                want = k;
            }
        }
        if (want < 0) {
            snprintf(msg, sizeof(msg), "aout is: none, module, speaker, headphones or bluetooth");
            return false;
        }
        int now = aout_current();
        if (now != want) {
            snprintf(msg, sizeof(msg), "aout is %s: sound goes to %s", k_kinds[want], k_kinds[now]);
            return false;
        }
        if (argc >= 4) {
            unsigned ms = (unsigned)strtoul(argv[3], NULL, 10);
            if (s_played_ms[want] < ms) {
                snprintf(msg, sizeof(msg), "aout is %s %u: only %u ms played there", k_kinds[want],
                         ms, (unsigned)s_played_ms[want]);
                return false;
            }
        }
        return true;
    }
    snprintf(msg, sizeof(msg), "unknown sound output command");
    return false;
}
