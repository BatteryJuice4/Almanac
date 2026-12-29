/*
 * aout.h — where sound plays (docs/audio-out.md): the audio module's speaker, the built-in
 * speaker, headphones in the built-in jack, or Bluetooth headphones, earbuds or a speaker.
 *
 * The outputs there now are kept newest first; the one in use is the newest, unless the user
 * picked another (aout_pick), which lasts until an output comes or goes. A change while
 * something plays stops it (os/audio.c). EVT_AOUT AOUT_EV_CHANGED tells screens to redraw.
 * The choice is not kept over a restart.
 *
 * Bluetooth headphones are remembered in the settings "bt.audio1".."bt.audio4" (as bt.h's
 * keyboard), the one used last first; the first is the one the HAL connects to.
 */
#ifndef PDA_OS_AOUT_H
#define PDA_OS_AOUT_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "os/evt.h"
#include "os/part.h"

typedef enum {
    AOUT_NONE = 0,
    AOUT_MODULE,     /* the audio module's (or a built-in serial audio part's) speaker */
    AOUT_SPEAKER,    /* the built-in speaker (the codec) */
    AOUT_HEADPHONES, /* the built-in jack */
    AOUT_BLUETOOTH,  /* the Bluetooth headphones connected */
    AOUT_KINDS
} aout_kind_t;

/* os/aout.c's own EVT_AOUT news (beside hal.h's HAL_AOUT_EV_*). */
enum { AOUT_EV_CHANGED = 16 };

#define AOUT_BT_MAX 4

void aout_init(void); /* after part_start() and bt_init() */
int aout_current(void);               /* AOUT_* */
bool aout_there(int kind);
int aout_list(int *out, int cap);     /* there now, newest first */
void aout_pick(int kind);             /* the user's choice; AOUT_NONE: the newest again */
bool aout_picked(void);
const char *aout_name(int kind);      /* "Speaker", "Headphones", the module's, the device's */
/* PDA_HERE_* for pda_feature(PDA_FEAT_SPEAKER): the module's link as part_src() says, else
 * built in while any other output is there. */
int aout_src(void);
static inline int aout_feature_src(int feat) /* part_src(), with every output for the speaker */
{
    return feat == PDA_FEAT_SPEAKER ? aout_src() : part_src(feat);
}

/* The OS's events: EVT_AOUT, EVT_BT, EVT_FEATURE. Returns true if it was only ours. */
bool aout_handle(const evt_t *e);

/* Sound on the current output when it is not the module (os/audio.c): 48 kHz stereo. */
bool aout_start(void);
int aout_room(void);
int aout_write(const int16_t *lr, int frames);
uint32_t aout_played(void);
void aout_volume(int volume);
void aout_stop(void);
/* An app's sound is playing on the codec, speaker or headphones (os/sounds.c: alerts on the
 * speaker wait for it; Bluetooth leaves the codec free). */
bool aout_busy(void);
/* Stops it as if the output had gone (the app hears it paused): for an alarm or a call. */
void aout_interrupt(void);

/* Bluetooth headphones: the remembered ones (the first is used), up to AOUT_BT_MAX. */
int aout_bt_list(hal_bt_dev_t *out, int cap);
void aout_bt_paired(const hal_bt_dev_t *dev); /* saves it first and uses it */
void aout_bt_use(const hal_bt_dev_t *dev);    /* moves it first and connects to it */
void aout_bt_forget(const hal_bt_dev_t *dev);
void aout_bt_init(void); /* bt_init(): tells the HAL which to use */

#endif
