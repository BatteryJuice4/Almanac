/*
 * radio.c — the radio receiver (os/radio.h, docs/radio.md). UNTESTED ON HARDWARE: runs
 * against the simulator's Si4735 (sim/radio_fake.c), written from AN332.
 *
 * States: off -> powering the part -> POWER_UP sent, waiting for CTS (up to 110 ms) -> the
 * crystal settling (500 ms, AN332 5.1.1) -> set up and tune -> waiting for STCINT -> playing.
 * While playing it looks once a second at the signal and empties the RDS FIFO (25 groups:
 * a little over two seconds of RDS), so the processor is woken once a second at most.
 */
#include "os/radio.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/media.h"
#include "os/os.h"
#include "os/part.h"
#include "os/sounds.h"
#include "os/tz.h"
#include "pda.h"
#include "rds.h"
#include "si4735.h"

#define TAG "radio"

#define ADDR           SI4735_ADDR_SEN_LOW /* SEN low on the module and on Rev 1 */
#define POWER_WAIT_MS  1000                /* for the part's supply to come */
#define BOOT_POLL_MS   20
#define BOOT_WAIT_MS   300 /* CTS after POWER_UP: 110 ms (Tables 31, 32), with room */
#define SETTLE_MS      500 /* the crystal, between POWER_UP and the first tune */
#define TUNE_POLL_MS   20
#define TUNE_WAIT_MS   1000
#define SEEK_WAIT_MS   30000 /* the whole AM band is ~24 s at worst (Table 32) */
#define LOOK_MS        1000  /* signal and RDS while playing */
#define WAKE_VOLUME    50    /* at least, while the alarm rings */
#define WAKE_SLEEP_MIN 60    /* the alarm's radio stops by itself after an hour */

enum { ST_OFF, ST_POWER, ST_BOOT, ST_SETTLE, ST_TUNE, ST_SEEK, ST_ON };

static int bus_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)ctx;
    return part_i2c(PDA_FEAT_RADIO, addr, tx, (int)ntx, rx, (int)nrx) < 0 ? -1 : 0;
}

static void bus_delay(void *ctx, unsigned us)
{
    (void)ctx;
    hal_delay_us(us); /* only while waiting for CTS: µs normally, 10 ms after SET_PROPERTY */
}

static const si4735_bus_t s_bus = {NULL, bus_xfer, bus_delay};

static struct {
    si4735_t dev;
    int st;
    int band;                   /* the band playing, or to play */
    int chip_band;              /* the band the chip is powered up in: RADIO_FM or RADIO_AM side */
    uint32_t khz;               /* where it is (or is going) */
    uint32_t last[RADIO_BANDS]; /* each band's last frequency */
    int seek_dir;
    uint64_t due;      /* the next tick, 0: none */
    uint64_t since;    /* when the state began */
    uint64_t sleep_at; /* the sleep timer, 0: none */
    bool muted;
    bool waking; /* started by the alarm (radio_wake): the buzzer if it fails */
    int src;     /* where the chip is: PDA_HERE_BUILTIN or PDA_HERE_MODULE */
    si4735_rsq_t rsq;
    bool have_rsq;
    rds_t rds;
    unsigned changes;
    radio_listener_t listener;
    char owner[32];
} s;

static radio_preset_t s_pre[RADIO_PRESETS_MAX];
static int s_pre_n = -1; /* -1: not read yet */

/* ---- Bands ---- */

static bool fm_side(int band)
{
    return band == RADIO_FM;
}

int radio_region(void)
{
    int r = cfg_get_int("radio.region", RADIO_REGION_AUTO);
    if (r >= RADIO_REGION_AMERICAS && r <= RADIO_REGION_JAPAN) {
        return r;
    }
    int z = tz_device_index();
    const char *id = z >= 0 && z < tz_zone_count ? tz_zones[z].id : "";
    if (!strncmp(id, "America/", 8) || !strncmp(id, "US/", 3) || !strcmp(id, "Pacific/Honolulu")) {
        return RADIO_REGION_AMERICAS;
    }
    if (!strcmp(id, "Asia/Tokyo")) {
        return RADIO_REGION_JAPAN;
    }
    return RADIO_REGION_WORLD;
}

bool radio_band(int band, uint32_t *lo, uint32_t *hi, uint32_t *step)
{
    int r = radio_region();
    uint32_t a, b, c;
    switch (band) {
    case RADIO_FM:
        if (r == RADIO_REGION_JAPAN) {
            a = 76000, b = 95000, c = 100;
        } else if (r == RADIO_REGION_AMERICAS) {
            a = 87500, b = 107900, c = 200;
        } else {
            a = 87500, b = 108000, c = 100;
        }
        break;
    case RADIO_AM:
        if (r == RADIO_REGION_AMERICAS) {
            a = 520, b = 1710, c = 10;
        } else {
            a = 522, b = r == RADIO_REGION_JAPAN ? 1629 : 1710, c = 9;
        }
        break;
    case RADIO_SW:
        a = 2300, b = 23000, c = 5; /* AN332 5.2 */
        break;
    case RADIO_LW:
        a = 153, b = 279, c = 9;
        break;
    default:
        a = b = c = 0; /* no such band: zeros, and false */
        break;
    }
    if (lo) {
        *lo = a;
    }
    if (hi) {
        *hi = b;
    }
    if (step) {
        *step = c;
    }
    return c != 0;
}

const char *radio_band_name(int band)
{
    static const char *const n[RADIO_BANDS] = {"", "FM", "AM", "SW", "LW"};
    return band > 0 && band < RADIO_BANDS ? n[band] : "";
}

void radio_freq_text(int band, uint32_t khz, char *out, int cap)
{
    if (band == RADIO_FM) {
        /* 101.1 MHz; 101.15 where the step allows it */
        if (khz % 100) {
            snprintf(out, (size_t)cap, "%lu.%02lu MHz", (unsigned long)(khz / 1000),
                     (unsigned long)(khz % 1000 / 10));
        } else {
            snprintf(out, (size_t)cap, "%lu.%lu MHz", (unsigned long)(khz / 1000),
                     (unsigned long)(khz % 1000 / 100));
        }
    } else if (band == RADIO_SW) {
        snprintf(out, (size_t)cap, "%lu.%03lu MHz", (unsigned long)(khz / 1000),
                 (unsigned long)(khz % 1000));
    } else {
        snprintf(out, (size_t)cap, "%lu kHz", (unsigned long)khz);
    }
}

static bool in_band(int band, uint32_t khz)
{
    uint32_t lo, hi;
    return radio_band(band, &lo, &hi, NULL) && khz >= lo && khz <= hi;
}

static uint32_t chip_freq(int band, uint32_t khz)
{
    return fm_side(band) ? khz / 10 : khz; /* FM in 10 kHz units */
}

static uint32_t from_chip(int band, uint32_t f)
{
    return fm_side(band) ? f * 10u : f;
}

/* ---- News ---- */

static void changed(unsigned c)
{
    s.changes |= c;
    if (s.listener) {
        s.listener(c);
    }
    evt_post_ctl(EVT_RADIO, 0, 0);
}

/* The API's state from ours. */
static int api_state(void)
{
    switch (s.st) {
    case ST_POWER:
    case ST_BOOT:
    case ST_SETTLE:
        return RADIO_STARTING;
    case ST_TUNE:
        return RADIO_TUNING;
    case ST_SEEK:
        return RADIO_SEEKING;
    case ST_ON:
        return RADIO_PLAYING;
    default:
        return RADIO_OFF;
    }
}

static void set_state(int st)
{
    int before = api_state();
    s.st = st;
    s.since = hal_time_ms();
    if (api_state() != before) {
        changed(RADIO_CH_STATE);
    }
}

static void due_in(int32_t ms)
{
    s.due = hal_time_ms() + (uint64_t)(ms < 0 ? 0 : ms);
}

/* ---- The receiver ---- */

/* The chip down; `release`: its power too (a module's rail, a built-in part's switch). */
static void chip_down(bool release)
{
    if (s.dev.state != SI4735_OFF) {
        si4735_power_down(&s.dev);
    }
    s.dev.state = SI4735_OFF;
    if (release) {
        part_keep_on(PDA_FEAT_RADIO, false);
    }
}

static void chip_off(void)
{
    chip_down(true);
}

static void fail(const char *why)
{
    LOG_W(TAG, "%s", why);
    if (s.waking) {
        snd_play(PDA_SOUND_ALARM); /* an alarm must sound: the buzzer instead */
    }
    chip_off();
    s.due = 0;
    s.sleep_at = 0;
    set_state(ST_OFF);
    changed(RADIO_CH_ERROR);
}

static void apply_volume(void)
{
    if (s.dev.state == SI4735_FM || s.dev.state == SI4735_AM) {
        int v = cfg_get_int("voice.volume", 70);
        v = v < 0 ? 0 : v > 100 ? 100 : v;
        if (s.waking && v < WAKE_VOLUME) {
            v = WAKE_VOLUME; /* an alarm is never silent */
        }
        si4735_volume(&s.dev, (uint8_t)((v * 63 + 50) / 100));
        si4735_mute(&s.dev, s.muted || v == 0);
    }
}

/* After power-up: the band's limits and steps, de-emphasis, volume, RDS. */
static bool setup(void)
{
    static bool told; /* the chip's name, once a start */
    si4735_rev_t rev;
    if (!told && si4735_get_rev(&s.dev, &rev) == SI4735_OK) {
        told = true; /* pn: the part number's last two digits, as a hex byte (0x23: Si4735) */
        LOG_I(TAG, "Si47%02u rev %c, firmware %s", rev.pn, rev.chip_rev, rev.fw);
    }
    uint32_t lo, hi, step;
    radio_band(s.band, &lo, &hi, &step);
    int r = si4735_set_band(&s.dev, (uint16_t)chip_freq(s.band, lo),
                            (uint16_t)chip_freq(s.band, hi), (uint16_t)chip_freq(s.band, step));
    if (!r && fm_side(s.band)) {
        r = si4735_set_property(&s.dev, SI4735_PROP_FM_DEEMPHASIS,
                                radio_region() == RADIO_REGION_AMERICAS ? 2 : 1);
        if (!r) {
            r = si4735_rds_enable(&s.dev, true);
        }
    }
    apply_volume();
    return r == SI4735_OK;
}

static bool start_tune(void)
{
    if (si4735_tune(&s.dev, (uint16_t)chip_freq(s.band, s.khz)) != SI4735_OK) {
        return false;
    }
    rds_reset(&s.rds);
    s.have_rsq = false;
    set_state(ST_TUNE);
    due_in(TUNE_POLL_MS);
    changed(RADIO_CH_TUNED | RADIO_CH_NAME | RADIO_CH_TEXT | RADIO_CH_SIGNAL);
    return true;
}

/* Starts from nothing: power, POWER_UP, settle, tune. */
static void start_chip(void)
{
    s.chip_band = s.band;
    s.src = part_src(PDA_FEAT_RADIO);
    part_keep_on(PDA_FEAT_RADIO, true);
    set_state(ST_POWER);
    due_in(0);
}

static void look(void)
{
    si4735_rsq_t q;
    if (si4735_rsq(&s.dev, &q) != SI4735_OK) {
        fail("the receiver stopped answering");
        return;
    }
    if (!s.have_rsq || q.rssi != s.rsq.rssi || q.snr != s.rsq.snr || q.stereo != s.rsq.stereo ||
        q.valid != s.rsq.valid) {
        s.rsq = q;
        s.have_rsq = true;
        changed(RADIO_CH_SIGNAL);
    }
    if (!fm_side(s.band)) {
        return;
    }
    si4735_rds_group_t g;
    for (int i = 0; i < 30 && si4735_rds_read(&s.dev, &g) > 0; i++) {
        rds_group(&s.rds, g.block, g.errors);
    }
    uint8_t c = rds_take_changes(&s.rds);
    unsigned out = 0;
    if (c & (RDS_CHANGED_PS | RDS_CHANGED_PI)) {
        out |= RADIO_CH_NAME;
    }
    if (c & (RDS_CHANGED_RT | RDS_CHANGED_PTY)) {
        out |= RADIO_CH_TEXT;
    }
    if (out) {
        changed(out);
    }
}

void radio_tick(void)
{
    uint64_t now = hal_time_ms();
    if (s.sleep_at && now >= s.sleep_at) {
        LOG_I(TAG, "sleep timer: off");
        radio_stop();
        return;
    }
    if (!s.due || now < s.due) {
        return;
    }
    s.due = 0;
    uint64_t in_state = now - s.since;
    switch (s.st) {
    case ST_POWER:
        if (!radio_there()) {
            fail("no receiver");
        } else if (part_powered(PDA_FEAT_RADIO)) {
            s.dev.state = SI4735_OFF;
            if (si4735_power_up_start(&s.dev, fm_side(s.band) ? SI4735_FUNC_FM : SI4735_FUNC_AM,
                                      SI4735_PU_XOSCEN, SI4735_OPMODE_ANALOG) != SI4735_OK) {
                fail("the receiver does not answer");
            } else {
                set_state(ST_BOOT);
                due_in(BOOT_POLL_MS);
            }
        } else if (in_state > POWER_WAIT_MS) {
            fail("the receiver got no power");
        } else {
            due_in(BOOT_POLL_MS);
        }
        break;
    case ST_BOOT:
        if (si4735_ready(&s.dev)) {
            set_state(ST_SETTLE);
            due_in(SETTLE_MS);
        } else if (s.dev.state == SI4735_OFF || in_state > BOOT_WAIT_MS) {
            fail("the receiver did not start");
        } else {
            due_in(BOOT_POLL_MS);
        }
        break;
    case ST_SETTLE:
        if (!setup() || !start_tune()) {
            fail("the receiver refused its settings");
        }
        break;
    case ST_TUNE:
    case ST_SEEK: {
        bool done = false;
        if (si4735_tune_done(&s.dev, &done) != SI4735_OK) {
            fail("the receiver stopped answering");
            break;
        }
        if (!done) {
            if (in_state > (s.st == ST_SEEK ? SEEK_WAIT_MS : TUNE_WAIT_MS)) {
                si4735_tune_t t;
                si4735_tune_status(&s.dev, true, &t); /* cancel */
                LOG_W(TAG, "tune or seek took too long");
                s.khz = from_chip(s.band, t.freq) ? from_chip(s.band, t.freq) : s.khz;
                set_state(ST_ON);
                changed(RADIO_CH_TUNED);
                due_in(LOOK_MS);
            } else {
                due_in(TUNE_POLL_MS);
            }
            break;
        }
        si4735_tune_t t;
        if (si4735_tune_status(&s.dev, false, &t) != SI4735_OK) {
            fail("the receiver stopped answering");
            break;
        }
        uint32_t khz = from_chip(s.band, t.freq);
        if (khz) {
            s.khz = khz;
            s.last[s.band] = khz;
            cfg_set_int("radio.band", s.band);
            char key[16];
            snprintf(key, sizeof(key), "radio.khz.%s", radio_band_name(s.band));
            cfg_set_int(key, (int32_t)khz);
        }
        s.rsq.rssi = t.rssi;
        s.rsq.snr = t.snr;
        s.rsq.valid = t.valid;
        s.rsq.stereo = false;
        s.have_rsq = true;
        rds_reset(&s.rds);
        set_state(ST_ON);
        changed(RADIO_CH_TUNED | RADIO_CH_SIGNAL | RADIO_CH_NAME | RADIO_CH_TEXT);
        due_in(fm_side(s.band) ? 300 : LOOK_MS); /* the first RDS a little sooner */
        break;
    }
    case ST_ON:
        look();
        if (s.st == ST_ON) {
            due_in(LOOK_MS);
        }
        break;
    default:
        break;
    }
}

int32_t radio_wait_ms(void)
{
    int64_t t = -1;
    uint64_t now = hal_time_ms();
    if (s.due) {
        t = s.due <= now ? 0 : (int64_t)(s.due - now);
    }
    if (s.sleep_at) {
        int64_t z = s.sleep_at <= now ? 0 : (int64_t)(s.sleep_at - now);
        t = t < 0 || z < t ? z : t;
    }
    return t > INT32_MAX ? INT32_MAX : (int32_t)t;
}

/* ---- What the apps ask ---- */

void radio_init(void)
{
    memset(&s, 0, sizeof(s));
    s.dev.bus = &s_bus;
    s.dev.addr = ADDR;
    s.band = cfg_get_int("radio.band", RADIO_FM);
    if (s.band <= 0 || s.band >= RADIO_BANDS) {
        s.band = RADIO_FM;
    }
    for (int b = 1; b < RADIO_BANDS; b++) {
        char key[16];
        snprintf(key, sizeof(key), "radio.khz.%s", radio_band_name(b));
        uint32_t lo;
        radio_band(b, &lo, NULL, NULL);
        s.last[b] = (uint32_t)cfg_get_int(key, (int32_t)lo);
    }
    s.khz = s.last[s.band];
}

bool radio_there(void)
{
    return part_src(PDA_FEAT_RADIO) != PDA_HERE_NO;
}

bool radio_play(int band, uint32_t khz, const char *owner)
{
    if (band <= 0 || band >= RADIO_BANDS || !radio_there()) {
        return false;
    }
    if (!khz) {
        khz = s.last[band];
    }
    uint32_t lo, hi, step;
    radio_band(band, &lo, &hi, &step);
    if (!in_band(band, khz)) {
        if (khz == s.last[band]) {
            khz = lo; /* the region changed since */
        } else {
            return false;
        }
    }
    snprintf(s.owner, sizeof(s.owner), "%s", owner ? owner : "");
    media_other_sound(); /* the music pauses */
    bool same_side = s.st != ST_OFF && fm_side(s.chip_band) == fm_side(band);
    s.band = band;
    s.khz = khz;
    if (same_side && s.st >= ST_TUNE) {
        /* Another band on the same function (AM, SW, LW): new limits, then tune. */
        if (!setup() || !start_tune()) {
            fail("the receiver refused its settings");
            return false;
        }
        return true;
    }
    if (same_side) {
        changed(RADIO_CH_TUNED); /* still starting: it tunes there when ready */
        return true;
    }
    chip_down(false); /* the other function (FM / AM) needs a new POWER_UP; the power stays */
    start_chip();
    changed(RADIO_CH_TUNED | RADIO_CH_NAME | RADIO_CH_TEXT | RADIO_CH_SIGNAL);
    return true;
}

bool radio_tune(uint32_t khz)
{
    if (!in_band(s.band, khz)) {
        return false;
    }
    if (s.st == ST_ON || s.st == ST_TUNE || s.st == ST_SEEK) {
        s.khz = khz;
        if (s.st == ST_SEEK) {
            si4735_tune_t t;
            si4735_tune_status(&s.dev, true, &t);
        }
        if (!start_tune()) {
            fail("the receiver stopped answering");
            return false;
        }
        return true;
    }
    return radio_play(s.band, khz, s.owner);
}

bool radio_step(int dir)
{
    uint32_t lo, hi, step;
    radio_band(s.band, &lo, &hi, &step);
    uint32_t k = s.khz;
    /* to the step's grid first, then one step; round the band's end */
    k = lo + (k - lo) / step * step;
    if (dir > 0) {
        k = k + step > hi ? lo : k + step;
    } else {
        k = k < lo + step ? lo + (hi - lo) / step * step : k - step;
    }
    return radio_tune(k);
}

bool radio_seek(int dir)
{
    if (s.st != ST_ON && s.st != ST_TUNE) {
        if (s.st == ST_OFF) {
            return radio_play(s.band, s.khz, s.owner); /* plays first; a second press seeks */
        }
        return false;
    }
    if (si4735_seek(&s.dev, dir > 0, true) != SI4735_OK) {
        fail("the receiver stopped answering");
        return false;
    }
    s.seek_dir = dir;
    rds_reset(&s.rds);
    s.have_rsq = false;
    set_state(ST_SEEK);
    due_in(TUNE_POLL_MS);
    changed(RADIO_CH_NAME | RADIO_CH_TEXT | RADIO_CH_SIGNAL);
    return true;
}

void radio_seek_cancel(void)
{
    if (s.st == ST_SEEK) {
        s.since = 0; /* the next tick cancels (too long) */
        due_in(0);
    }
}

void radio_stop(void)
{
    bool was = s.st != ST_OFF;
    chip_off();
    s.due = 0;
    s.sleep_at = 0;
    if (was) {
        set_state(ST_OFF);
    }
}

void radio_volume_changed(void)
{
    apply_volume();
}

void radio_mute(bool on)
{
    s.muted = on;
    apply_volume();
    changed(RADIO_CH_STATE);
}

bool radio_muted(void)
{
    return s.muted;
}

bool radio_playing(void)
{
    return s.st != ST_OFF;
}

void radio_status(radio_status_t *out)
{
    memset(out, 0, sizeof(*out));
    out->state = api_state();
    out->band = s.band;
    out->khz = s.khz;
    if (s.st == ST_ON && s.have_rsq) {
        out->rssi = s.rsq.rssi;
        out->snr = s.rsq.snr;
        out->valid = s.rsq.valid;
        out->stereo = s.rsq.stereo;
    }
    if (s.st == ST_ON && fm_side(s.band)) {
        out->pty = s.rds.pty;
        out->pi = s.rds.pi;
        snprintf(out->name, sizeof(out->name), "%s", s.rds.ps);
        snprintf(out->text, sizeof(out->text), "%s", s.rds.rt);
        /* trailing spaces of an 8-character name */
        for (int n = (int)strlen(out->name); n > 0 && out->name[n - 1] == ' '; n--) {
            out->name[n - 1] = 0;
        }
    }
}

const char *radio_owner(void)
{
    return s.owner;
}

unsigned radio_take_changes(void)
{
    unsigned c = s.changes;
    s.changes = 0;
    return c;
}

void radio_listen(radio_listener_t fn)
{
    s.listener = fn;
}

void radio_sleep_after(int minutes)
{
    s.sleep_at = minutes > 0 && s.st != ST_OFF ? hal_time_ms() + (uint64_t)minutes * 60000u : 0;
    changed(RADIO_CH_STATE);
}

int32_t radio_sleep_left_s(void)
{
    if (!s.sleep_at) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    return now >= s.sleep_at ? 0 : (int32_t)((s.sleep_at - now + 999) / 1000);
}

void radio_other_sound(void)
{
    if (s.st != ST_OFF) {
        radio_stop();
    }
}

void radio_handle(const evt_t *e)
{
    if (s.st == ST_OFF) {
        return;
    }
    if (e->type == EVT_FEATURE && e->ctl.id == PDA_FEAT_RADIO) {
        if (e->ctl.value == PDA_HERE_NO) {
            s.dev.state = SI4735_OFF; /* nothing to talk to */
            fail("the receiver went away");
        }
        return;
    }
    if (part_event(e, PDA_FEAT_RADIO) == EXP_EV_READY && s.st != ST_POWER &&
        part_src(PDA_FEAT_RADIO) != s.src) {
        /* Another source (a module over the built-in one, or back): start afresh there (the
         * same one saying it is ready again must not: a second POWER_UP is refused). */
        int band = s.band;
        uint32_t khz = s.khz;
        s.dev.state = SI4735_OFF;
        s.st = ST_OFF;
        radio_play(band, khz, s.owner);
    }
}

/* ---- Presets (PDA/radio/presets.json) ----
 * {"version": 1, "presets": [{"band": "fm", "khz": 101100, "name": "Jazz FM"}, ...]} */

static int band_by_name(const char *n)
{
    for (int b = 1; b < RADIO_BANDS; b++) {
        const char *bn = radio_band_name(b);
        if ((n[0] | 0x20) == (bn[0] | 0x20) && (n[1] | 0x20) == (bn[1] | 0x20) && !n[2]) {
            return b;
        }
    }
    return 0;
}

#define PRESETS_FILE_MAX 8192 /* RADIO_PRESETS_MAX entries of about 60 bytes, and room */

static void presets_parse(const char *buf, int len);

static void presets_load(void)
{
    s_pre_n = 0;
    size_t mark = os_app_heap_mark(); /* the text only while it is read */
    char *buf = os_app_alloc(PRESETS_FILE_MAX);
    int len = buf ? fs_read_file(RADIO_PRESETS, buf, PRESETS_FILE_MAX) : -1;
    if (len > 0) {
        presets_parse(buf, len);
    }
    os_app_heap_release(mark);
}

static void presets_parse(const char *buf, int len)
{
    json_t j;
    json_init(&j, buf, (size_t)len);
    if (!json_obj_begin(&j)) {
        LOG_W(TAG, "presets.json is not an object");
        return;
    }
    char key[16];
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "presets") || !json_arr_begin(&j)) {
            json_skip(&j);
            continue;
        }
        while (json_arr_next(&j)) {
            radio_preset_t p = {0};
            char bname[8] = "";
            int32_t khz = 0;
            if (!json_obj_begin(&j)) {
                json_skip(&j);
                continue;
            }
            char k2[16];
            while (json_obj_key(&j, k2, sizeof(k2))) {
                if (!strcmp(k2, "band")) {
                    json_get_str(&j, bname, sizeof(bname));
                } else if (!strcmp(k2, "khz")) {
                    json_get_int(&j, &khz);
                } else if (!strcmp(k2, "name")) {
                    json_get_str(&j, p.name, sizeof(p.name));
                } else {
                    json_skip(&j);
                }
            }
            p.band = band_by_name(bname);
            p.khz = khz > 0 ? (uint32_t)khz : 0;
            uint32_t lo, hi;
            if (p.band && radio_band(p.band, &lo, &hi, NULL) && p.khz >= 100 && p.khz <= 108000 &&
                s_pre_n < RADIO_PRESETS_MAX) {
                s_pre[s_pre_n++] = p; /* kept even outside this region's band: it may travel */
            }
        }
    }
}

static bool presets_save(void)
{
    if (fs_mkdirs(RADIO_DIR) != 0) {
        return false;
    }
    fs_writer_t w;
    if (fs_writer_open(&w, RADIO_PRESETS) != 0) {
        return false;
    }
    fs_writer_puts(&w, "{\"version\": 1, \"presets\": [");
    for (int i = 0; i < s_pre_n; i++) {
        char b[3] = {(char)(radio_band_name(s_pre[i].band)[0] | 0x20),
                     (char)(radio_band_name(s_pre[i].band)[1] | 0x20), 0};
        fs_writer_printf(&w, "%s\n  {\"band\": \"%s\", \"khz\": %lu, \"name\": ", i ? "," : "", b,
                         (unsigned long)s_pre[i].khz);
        json_write_str(&w, s_pre[i].name);
        fs_writer_puts(&w, "}");
    }
    fs_writer_puts(&w, "\n]}\n");
    return fs_writer_commit(&w) == 0;
}

static void need_presets(void)
{
    if (s_pre_n < 0) {
        presets_load();
    }
}

void radio_presets_reload(void)
{
    s_pre_n = -1;
}

int radio_preset_count(void)
{
    need_presets();
    return s_pre_n;
}

bool radio_preset_get(int i, radio_preset_t *out)
{
    need_presets();
    if (i < 0 || i >= s_pre_n) {
        return false;
    }
    *out = s_pre[i];
    return true;
}

int radio_preset_find(int band, uint32_t khz)
{
    need_presets();
    for (int i = 0; i < s_pre_n; i++) {
        if (s_pre[i].band == band && s_pre[i].khz == khz) {
            return i;
        }
    }
    return -1;
}

int radio_preset_add(int band, uint32_t khz, const char *name)
{
    if (band <= 0 || band >= RADIO_BANDS || !khz) {
        return -1;
    }
    int i = radio_preset_find(band, khz);
    if (i < 0) {
        if (s_pre_n >= RADIO_PRESETS_MAX) {
            return -1;
        }
        i = s_pre_n++;
        s_pre[i].band = band;
        s_pre[i].khz = khz;
    }
    snprintf(s_pre[i].name, sizeof(s_pre[i].name), "%s", name ? name : "");
    if (!presets_save()) {
        s_pre_n = -1; /* read the card's again */
        return -1;
    }
    return i;
}

bool radio_preset_rename(int i, const char *name)
{
    need_presets();
    if (i < 0 || i >= s_pre_n) {
        return false;
    }
    snprintf(s_pre[i].name, sizeof(s_pre[i].name), "%s", name ? name : "");
    return presets_save();
}

bool radio_preset_remove(int i)
{
    need_presets();
    if (i < 0 || i >= s_pre_n) {
        return false;
    }
    memmove(&s_pre[i], &s_pre[i + 1], sizeof(s_pre[0]) * (size_t)(s_pre_n - i - 1));
    s_pre_n--;
    return presets_save();
}

bool radio_preset_move(int from, int to)
{
    need_presets();
    if (from < 0 || from >= s_pre_n || to < 0 || to >= s_pre_n) {
        return false;
    }
    radio_preset_t p = s_pre[from];
    if (from < to) {
        memmove(&s_pre[from], &s_pre[from + 1], sizeof(p) * (size_t)(to - from));
    } else {
        memmove(&s_pre[to + 1], &s_pre[to], sizeof(p) * (size_t)(from - to));
    }
    s_pre[to] = p;
    return presets_save();
}

bool radio_wake(void)
{
    if (!radio_there()) {
        return false;
    }
    radio_status_t st;
    radio_status(&st);
    s.waking = true; /* before it starts: its volume, and the buzzer if it fails */
    if (!radio_play(st.band, 0, "clock")) {
        s.waking = false;
        return false;
    }
    apply_volume();
    radio_sleep_after(WAKE_SLEEP_MIN);
    return true;
}

void radio_wake_end(bool keep)
{
    if (!s.waking) {
        return;
    }
    s.waking = false;
    snd_stop(); /* the buzzer, if the receiver failed */
    if (keep) {
        apply_volume(); /* the user's own volume again */
    } else {
        radio_stop();
    }
}
