/*
 * radio.h — the FM / AM / shortwave / longwave radio (docs/radio.md): a Skyworks Si4735
 * receiver built into the device or on the Radio module, the same code either way
 * (part_i2c(PDA_FEAT_RADIO), os/part.h). Driver: third_party/si4735-driver.
 *
 * The receiver plays by itself: once tuned, its sound goes to the speaker or headphones
 * (the module's own jack and amplifier; Rev 1's codec) without the processor, so the radio
 * goes on after the app that started it stops and while the device is "off" (it dozes, as
 * for music). Music and the radio take turns: one starting stops the other.
 *
 * Nothing here blocks for long: power-up, tuning and seeking are started and then followed
 * from radio_tick() (os.c calls it, and radio_wait_ms() says when it is next due). The
 * chip's slow parts: power-up 110 ms, a tune 60-80 ms, a seek up to 200 ms per AM channel.
 *
 * Bands and their steps follow the user's region (setting "radio.region"); the presets are
 * PDA/radio/presets.json on the card (RADIO_PRESETS), a file the user may edit.
 */
#ifndef PDA_OS_RADIO_H
#define PDA_OS_RADIO_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

#define RADIO_DIR         "/sd/PDA/radio"
#define RADIO_PRESETS     RADIO_DIR "/presets.json"
#define RADIO_PRESETS_MAX 40
#define RADIO_NAME_MAX    24 /* a preset's name, with its 0 */

/* pda.h's PDA_RADIO_FM ... (the numbers are the API's) */
enum { RADIO_FM = 1, RADIO_AM = 2, RADIO_SW = 3, RADIO_LW = 4, RADIO_BANDS = 5 };
/* pda.h's PDA_RADIO_OFF ... */
enum {
    RADIO_OFF = 0,      /* not playing */
    RADIO_STARTING = 1, /* powering up */
    RADIO_TUNING = 2,
    RADIO_SEEKING = 3,
    RADIO_PLAYING = 4,
};
/* Regions ("radio.region"): which FM band, steps and de-emphasis. */
enum {
    RADIO_REGION_AUTO = 0,     /* from the time zone */
    RADIO_REGION_AMERICAS = 1, /* FM 87.5-107.9 MHz in 200 kHz, 75 us; AM 520-1710 in 10 kHz */
    RADIO_REGION_WORLD = 2,    /* FM 87.5-108 MHz in 100 kHz, 50 us; AM 522-1710 in 9 kHz */
    RADIO_REGION_JAPAN = 3,    /* FM 76-95 MHz in 100 kHz, 50 us; AM 522-1629 in 9 kHz */
};
/* What changed, for listeners and radio_take_changes(): pda.h's PDA_RADIO_EV_* */
#define RADIO_CH_STATE  0x01u /* off, starting, tuning, seeking, playing */
#define RADIO_CH_TUNED  0x02u /* another frequency (a tune or a seek ended) */
#define RADIO_CH_SIGNAL 0x04u /* strength, stereo */
#define RADIO_CH_NAME   0x08u /* the station's name (RDS) */
#define RADIO_CH_TEXT   0x10u /* its radio text or programme type (RDS) */
#define RADIO_CH_ERROR  0x20u /* the receiver stopped answering, or went away */

typedef struct {
    int state;    /* RADIO_OFF ... */
    int band;     /* RADIO_FM ... */
    uint32_t khz; /* the frequency, in kHz (FM 101.1 MHz = 101100) */
    int rssi;     /* dBuV, 0 when not known */
    int snr;      /* dB */
    bool valid;   /* a station by the receiver's thresholds */
    bool stereo;
    int pty;       /* RDS programme type, 0 none */
    uint16_t pi;   /* RDS station identity, 0 none */
    char name[9];  /* RDS station name, "" none */
    char text[65]; /* RDS radio text, "" none */
} radio_status_t;

typedef struct {
    int band;
    uint32_t khz;
    char name[RADIO_NAME_MAX];
} radio_preset_t;

void radio_init(void); /* at start, before the services' news */

/* Is there a receiver (built in or a module)? */
bool radio_there(void);
/* Plays `band` at `khz` (0: where that band was last). False if there is no receiver or
 * the frequency is outside the band. `owner`: the app's id ("" for the system). */
bool radio_play(int band, uint32_t khz, const char *owner);
/* Tunes to another frequency in the band playing (or starts it). */
bool radio_tune(uint32_t khz);
/* One step up (+1) or down (-1) in the band's spacing. */
bool radio_step(int dir);
/* Seeks the next station up (+1) or down (-1), round the band's end. */
bool radio_seek(int dir);
void radio_seek_cancel(void);
void radio_stop(void);
/* The volume setting ("voice.volume", 0..100) changed; mute keeps the setting. */
void radio_volume_changed(void);
void radio_mute(bool on);
bool radio_muted(void);

bool radio_playing(void); /* RADIO_STARTING..RADIO_PLAYING: it keeps the device dozing */
void radio_status(radio_status_t *out);
const char *radio_owner(void);
/* What changed since the last call (RADIO_CH_*), for the built-in app. */
unsigned radio_take_changes(void);
/* One listener (os/pda_radio.c) hears each change as it happens. */
typedef void (*radio_listener_t)(unsigned changed);
void radio_listen(radio_listener_t fn);

/* Turns itself off after `minutes` (0: no sleep timer). radio_sleep_left_s: -1 if none. */
void radio_sleep_after(int minutes);
int32_t radio_sleep_left_s(void);

/* The band's limits and step in the user's region (kHz). False for no such band. */
bool radio_band(int band, uint32_t *lo, uint32_t *hi, uint32_t *step);
int radio_region(void); /* RADIO_REGION_AMERICAS.. (never AUTO: worked out) */
/* "FM", "AM", "SW", "LW". */
const char *radio_band_name(int band);
/* "101.1 MHz", "810 kHz", "9.58 MHz" as people write each band's frequencies. */
void radio_freq_text(int band, uint32_t khz, char *out, int cap);

/* Presets: kept in RADIO_PRESETS, read when first asked for. */
int radio_preset_count(void);
bool radio_preset_get(int i, radio_preset_t *out);
/* Adds (or renames, if band and frequency are there already): its index, or -1 (full,
 * or the card can't be written). */
int radio_preset_add(int band, uint32_t khz, const char *name);
bool radio_preset_rename(int i, const char *name);
bool radio_preset_remove(int i);
bool radio_preset_move(int from, int to);
/* The preset at this band and frequency, or -1. */
int radio_preset_find(int band, uint32_t khz);
/* Reads the file again (it changed on the card). */
void radio_presets_reload(void);

/* The Clock's "wake to radio" (os/alarm.c): plays the last station, at least half volume,
 * with an hour's sleep timer; the buzzer instead if the receiver fails. False if there is
 * none. radio_wake_end(keep) after the alert: the radio goes on (OK) or stops (Snooze). */
bool radio_wake(void);
void radio_wake_end(bool keep);

/* For os.c: when radio_tick() is next due (ms, -1 never), and the tick. */
int32_t radio_wait_ms(void);
void radio_tick(void);
/* Music started (os/media.c): the radio stops. */
void radio_other_sound(void);
/* Part news (EVT_EXP / EVT_PART, EVT_FEATURE): the receiver came back or went away. */
void radio_handle(const evt_t *e);

#endif
