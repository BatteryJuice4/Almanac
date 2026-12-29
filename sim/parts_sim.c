/*
 * parts_sim.c — the simulated device's own parts (hal_features, hal_part_*; hal.h,
 * docs/porting.md). Any of the fake modules can be built in instead: `--builtin gps,mesh`
 * or a script's `part builtin gps` (from the next `restart`). The same fake then talks over
 * a serial port of its own. A fake is one device: while the built-in part is powered it is
 * that one, otherwise the module's (sim_part_owns).
 * `--without nfc` / `part without nfc` takes a feature away that the device otherwise has.
 * `--builtin speaker` is the codec with a speaker and a headphone jack (aout_fake.c).
 */
#include <stdio.h>
#include <string.h>

#include "aout_fake.h"
#include "audio_fake.h"
#include "camera_fake.h"
#include "cell_fake.h"
#include "env_fake.h"
#include "fprint_fake.h"
#include "gps_fake.h"
#include "hal.h"
#include "kbd_fake.h"
#include "os/aud_proto.h"
#include "os/exp.h"
#include "os/part.h"
#include "phone_sim.h"
#include "radio_fake.h"
#include "sim.h"
#include "thermal_fake.h"

typedef struct {
    const char *key; /* as `exp insert` calls the module */
    hal_part_t part;
} kind_t;

#define APP (EXP_FLAG_UART | EXP_FLAG_APP_POWER)
static const kind_t s_kinds[] = {
    {"gps", {"Built-in GPS", HAL_FEAT(PDA_FEAT_LOCATION), APP, 9600, "gps"}},
    {"camera", {"Built-in camera", HAL_FEAT(PDA_FEAT_CAMERA), APP, 2000000, "camera"}},
    {"audio",
     {"Built-in audio", HAL_FEAT(PDA_FEAT_MICROPHONE) | HAL_FEAT(PDA_FEAT_SPEAKER), APP, 921600,
      "voice"}},
    {"mesh", {"Built-in radio", HAL_FEAT(PDA_FEAT_MESH), EXP_FLAG_UART, 115200, NULL}},
    {"cellular", {"Built-in modem", HAL_FEAT(PDA_FEAT_CELLULAR), APP, 115200, NULL}},
    {"env", {"Built-in sensors", HAL_FEAT(PDA_FEAT_CLIMATE), 0, 0, NULL}},
    {"thermal", {"Built-in thermal camera", HAL_FEAT(PDA_FEAT_THERMAL), APP, 921600, "thermal"}},
    {"fingerprint",
     {"Built-in reader", HAL_FEAT(PDA_FEAT_FINGERPRINT), APP, 57600, "security"}},
    {"keyboard", {"Built-in keyboard", HAL_FEAT(PDA_FEAT_KEYBOARD), EXP_FLAG_UART, 115200, NULL}},
    {"radio", {"Built-in radio receiver", HAL_FEAT(PDA_FEAT_RADIO), EXP_FLAG_APP_POWER, 0, "radio"}},
};
#define KINDS ((int)(sizeof(s_kinds) / sizeof(s_kinds[0])))
#define RX    1024

typedef struct {
    int kind;
    bool on, uart, posted;
    uint8_t rx[RX];
    int n;
} slot_t;

static slot_t s_slot[KINDS];
static int s_n;             /* the parts of this start (they don't change until the next) */
static unsigned s_want;     /* kinds built in, for the next start */
static uint32_t s_without;  /* features taken away */
static bool s_no_buzzer;    /* "without buzzer": alert sounds only on a fitted speaker */
static int s_tone_out = HAL_TONE_BUZZER;

static int kind_of(const char *key)
{
    for (int i = 0; i < KINDS; i++) {
        if (!strcmp(s_kinds[i].key, key)) {
            return i;
        }
    }
    return -1;
}

bool sim_part_set(const char *list, bool builtin)
{
    char b[128];
    snprintf(b, sizeof(b), "%s", list);
    for (char *t = strtok(b, ", "); t; t = strtok(NULL, ", ")) {
        if (builtin) {
            if (!strcmp(t, "none")) {
                s_want = 0;
                sim_aout_fit(false);
                sim_torch_fit(false);
                continue;
            }
            if (!strcmp(t, "torch")) { /* the flashlight beside the camera (phone_sim.c) */
                sim_torch_fit(true);
                continue;
            }
            if (!strcmp(t, "speaker")) { /* a codec with a speaker and a jack (aout_fake.c) */
                sim_aout_fit(true);
                continue;
            }
            int k = kind_of(t);
            if (k < 0) {
                return false;
            }
            s_want |= 1u << k;
        } else {
            if (!strcmp(t, "none")) {
                s_without = 0;
                s_no_buzzer = false;
                continue;
            }
            if (!strcmp(t, "buzzer")) { /* the speaker, if fitted, plays the alerts */
                s_no_buzzer = true;
                continue;
            }
            int f = part_by_name(t);
            if (!f) {
                return false;
            }
            s_without |= HAL_FEAT(f);
        }
    }
    return true;
}

/* The fake itself, plugged into the built-in port or let go. */
static void plug(int kind, bool on)
{
    const char *k = s_kinds[kind].key;
    if (!strcmp(k, "gps")) {
        sim_gps_plugged(on);
    } else if (!strcmp(k, "camera")) {
        sim_camera_plugged(on);
    } else if (!strcmp(k, "audio")) {
        sim_audio_plugged(on, AUD_CAP_RECORD | AUD_CAP_PLAY, "Built-in audio");
    } else if (!strcmp(k, "mesh")) {
        sim_mesh_plugged(on);
    } else if (!strcmp(k, "cellular")) {
        if (on) {
            sim_cell_plugged(true);
        }
        sim_cell_power(on);
    } else if (!strcmp(k, "env")) {
        sim_env_plugged(on, true);
    } else if (!strcmp(k, "radio")) {
        sim_radio_plugged(on);
    } else if (!strcmp(k, "thermal")) {
        sim_thermal_plugged(on);
    } else if (!strcmp(k, "fingerprint")) {
        if (on) {
            sim_fprint_plugged(true);
        }
        sim_fprint_power(on);
    } else if (!strcmp(k, "keyboard")) {
        if (on) {
            sim_kbd_plugged(true);
        }
        sim_kbd_power(on);
    }
}

void sim_parts_boot(void)
{
    sim_aout_boot();
    for (int i = 0; i < s_n; i++) {
        if (s_slot[i].on) {
            plug(s_slot[i].kind, false);
        }
    }
    memset(s_slot, 0, sizeof(s_slot));
    s_n = 0;
    for (int k = 0; k < KINDS; k++) {
        if (s_want & (1u << k)) {
            s_slot[s_n++].kind = k;
        }
    }
}

static slot_t *slot_of(int feat)
{
    for (int i = 0; i < s_n; i++) {
        if (s_kinds[s_slot[i].kind].part.features & HAL_FEAT(feat)) {
            return &s_slot[i];
        }
    }
    return NULL;
}

bool sim_part_owns(int feat)
{
    slot_t *s = slot_of(feat);
    return s && s->on;
}

int sim_link_feed(int feat, const uint8_t *data, int len)
{
    slot_t *s = slot_of(feat);
    if (!s || !s->on) {
        return sim_exp_uart_feed(data, len);
    }
    if (!s->uart) {
        return -1;
    }
    int n = len < RX - s->n ? len : RX - s->n;
    if (n <= 0) {
        return 0;
    }
    memcpy(s->rx + s->n, data, (size_t)n);
    s->n += n;
    if (!s->posted) {
        s->posted = true;
        evt_post_ctl(EVT_PART, HAL_EXP_EV_UART, (int)(s - s_slot));
    }
    return n;
}

void sim_link_int(int feat)
{
    slot_t *s = slot_of(feat);
    if (!s || !s->on) {
        sim_exp_int();
    } else {
        evt_post_ctl(EVT_PART, HAL_EXP_EV_INT, (int)(s - s_slot));
    }
}

bool sim_link_powered(int feat)
{
    return sim_part_owns(feat) || sim_exp_powered();
}

/* ---- The HAL ---- */

uint32_t hal_features(void)
{
    uint32_t f = HAL_FEAT(PDA_FEAT_WIFI) | HAL_FEAT(PDA_FEAT_BLUETOOTH) | HAL_FEAT(PDA_FEAT_NFC) |
                 HAL_FEAT(PDA_FEAT_REMOTE) | HAL_FEAT(PDA_FEAT_IRBEAM) | HAL_FEAT(PDA_FEAT_TOUCH) |
                 HAL_FEAT(PDA_FEAT_LIGHT) | HAL_FEAT(PDA_FEAT_CARD) | HAL_FEAT(PDA_FEAT_MODULES) |
                 HAL_FEAT(PDA_FEAT_VIBRATE) | (hal_tone_outs() ? HAL_FEAT(PDA_FEAT_SOUND) : 0);
    if (hal_lcd_info()->color) {
        f |= HAL_FEAT(PDA_FEAT_COLOR);
    }
    return f & ~s_without;
}

/* Where alert tones play (port/common/tones.c on a device): the simulated buzzer unless
 * "without buzzer", the speaker when one is fitted ("builtin speaker"). The PC plays them
 * through its own speaker either way (hal_tones()). */
int hal_tone_outs(void)
{
    return (s_no_buzzer ? 0 : HAL_TONE_BUZZER) |
           ((hal_aout_caps() & HAL_AOUT_SPEAKER) ? HAL_TONE_SPEAKER : 0);
}

void hal_tone_out(int where, int volume)
{
    (void)volume;
    if (where != s_tone_out) {
        s_tone_out = where;
        LOG_I("parts", "alert tones on the %s", where == HAL_TONE_SPEAKER ? "speaker" : "buzzer");
    }
}

int sim_tone_out(void)
{
    return s_tone_out;
}

void hal_tones_free(void)
{
}

int hal_part_count(void)
{
    return s_n;
}

const hal_part_t *hal_part(int i)
{
    return &s_kinds[s_slot[i].kind].part;
}

void hal_part_power(int i, bool on)
{
    slot_t *s = &s_slot[i];
    if (on == s->on) {
        return;
    }
    s->uart = s->posted = false;
    s->n = 0;
    s->on = on;
    plug(s->kind, on);
    if (!on) {
        sim_exp_fakes_power(); /* the fake may be the module now */
    }
}

bool hal_part_uart_open(int i, uint32_t baud)
{
    (void)baud;
    slot_t *s = &s_slot[i];
    s->uart = s->on;
    s->posted = false;
    s->n = 0;
    return s->uart;
}

void hal_part_uart_close(int i)
{
    s_slot[i].uart = false;
}

int hal_part_uart_write(int i, const uint8_t *data, int len)
{
    if (!s_slot[i].uart) {
        return 0;
    }
    const char *k = s_kinds[s_slot[i].kind].key;
    if (!strcmp(k, "camera")) {
        sim_camera_from_pda(data, len);
    } else if (!strcmp(k, "audio")) {
        sim_audio_from_pda(data, len);
    } else if (!strcmp(k, "mesh")) {
        sim_mesh_from_pda(data, len);
    } else if (!strcmp(k, "cellular")) {
        sim_cell_from_pda(data, len);
    } else if (!strcmp(k, "thermal")) {
        sim_thermal_from_pda(data, len);
    } else if (!strcmp(k, "fingerprint")) {
        sim_fprint_from_pda(data, len);
    } else if (!strcmp(k, "keyboard")) {
        sim_kbd_from_pda(data, len);
    }
    return len;
}

int hal_part_uart_read(int i, uint8_t *buf, int cap)
{
    slot_t *s = &s_slot[i];
    int n = s->n < cap ? s->n : cap;
    memcpy(buf, s->rx, (size_t)n);
    memmove(s->rx, s->rx + n, (size_t)(s->n - n));
    s->n -= n;
    if (s->n == 0) {
        s->posted = false;
    }
    return n;
}

int hal_part_i2c(int i, uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    if (!s_slot[i].on) {
        return -1;
    }
    return !strcmp(s_kinds[s_slot[i].kind].key, "radio") ? sim_radio_i2c(addr, tx, ntx, rx, nrx)
                                                         : sim_env_i2c(addr, tx, ntx, rx, nrx);
}
