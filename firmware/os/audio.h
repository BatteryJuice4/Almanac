/*
 * audio.h — recording and playing through an expansion module (docs/audio.md): the audio
 * module (microphone and speaker) or the camera module (its microphone only). Recordings
 * are WAV files, IMA ADPCM at 16 kHz (os/wav.h); any mono IMA ADPCM or 16-bit PCM WAV
 * plays. Playing goes where os/aout.h says: the module, or the built-in speaker, headphones
 * or Bluetooth headphones, for which the PDA decodes the file itself (docs/audio-out.md).
 *
 * The Voice Memo app opens a session with memory from its heap (no static SRAM is used)
 * and passes EVT_EXP events to audio_handle(); news comes back through the listener.
 */
#ifndef PDA_OS_AUDIO_H
#define PDA_OS_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/aud_proto.h"
#include "os/evt.h"

typedef enum {
    AUDIO_EV_INFO = 1, /* the module answered: audio_info() */
    AUDIO_EV_LEVEL,    /* the time or level moved (a few times a second) */
    AUDIO_EV_STOPPED,  /* recording stopped by itself: audio_error() says why */
    AUDIO_EV_PLAYED,   /* playing reached the end */
    AUDIO_EV_ERROR,    /* the module reported a problem: audio_error() */
    AUDIO_EV_PAUSED,   /* playing stopped before the end: the sound moved to another output,
                          or the headphones' pause button; audio_play_ms() says where */
} audio_ev_t;

typedef void (*audio_listener_t)(audio_ev_t ev);

size_t audio_mem_size(void);
/* Starts a session (asks the module what it has). mem: audio_mem_size() bytes, kept until
 * audio_close(). */
void audio_open(void *mem, size_t cap, audio_listener_t fn);
/* Stops playing, and stops recording keeping what was recorded. */
void audio_close(void);
bool audio_ready(void);             /* the module answered */
const aud_info_t *audio_info(void); /* NULL until then */
bool audio_can(unsigned caps);      /* ready and has AUD_CAP_* */
/* Something to play on: the module's speaker, or another output (os/aout.h). */
bool audio_can_play(void);

/* Records into a new file at path (replaced if there). gain 0..100 (50 = as it is). */
bool audio_record(const char *path, int gain);
/* Hears instead of recording: decoded samples go into ring (cap of them, the oldest lost
 * when it is full), and AUDIO_EV_LEVEL comes about 16 times a second. Until audio_close(). */
bool audio_listen(int16_t *ring, int cap, int gain);
/* Takes up to max samples out of the ring; returns how many, or with out NULL how many wait. */
int audio_heard(int16_t *out, int max);
/* Stops and saves. Returns the recording's length in ms. */
uint32_t audio_record_stop(void);
bool audio_recording(void);
uint32_t audio_record_ms(void);
int audio_lost_blocks(void); /* blocks lost on the wire (filled with silence) */

/* Plays the WAV at path from from_ms. False (audio_error() says why) if it can't. */
bool audio_play(const char *path, uint32_t from_ms, int volume);
/* Stops; returns where it stopped (ms), to go on from there. */
uint32_t audio_play_stop(void);
bool audio_playing(void);
uint32_t audio_play_ms(void);
uint32_t audio_play_len_ms(void);
void audio_volume(int volume);

int audio_level(void); /* 0..100: the loudest sound in the last block heard */
const char *audio_error(void);

void audio_handle(const evt_t *e); /* EVT_EXP from the app */

/* From os/aout.c, for the session open now (whoever opened it). */
void audio_output_room(void);    /* the output has room for more */
void audio_output_moved(void);   /* another output is in use: playing stops */
void audio_output_key(int key);  /* a button on headphones (HAL_AOUT_KEY_*) */

#endif
