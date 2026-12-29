/*
 * media.h — the music player (docs/music.md): a queue of MP3, Opus or WAV files that plays on
 * the built-in speaker, headphones or Bluetooth headphones (os/aout.h) and goes on after the
 * app that started it has stopped, and while the device is "off" (it dozes, as for a GPS
 * track). The headphones' buttons and the Now Playing screen work it; the app that started it
 * hears what happens (PDA_EVT_MEDIA, os/pda_media.c). Voice memos and pda_play pause it.
 *
 * Podcasts (PDA/podcasts/) remember where each one was left, and whether it was heard to the
 * end, in PDA/podcasts/.positions.txt.
 */
#ifndef PDA_OS_MEDIA_H
#define PDA_OS_MEDIA_H

#include <stdbool.h>
#include <stdint.h>

#include "os/media_dec.h"

#define MEDIA_QUEUE_MAX 1000
#define MEDIA_MUSIC_DIR   "/sd/PDA/music"
#define MEDIA_PODCAST_DIR "/sd/PDA/podcasts"
#define MEDIA_POS_FILE    MEDIA_PODCAST_DIR "/.positions.txt"
#define MEDIA_BOOK_DIR      "/sd/PDA/audiobooks" /* pda.h revision 74: "Book/01 Chapter.mp3" */
#define MEDIA_BOOK_POS_FILE MEDIA_BOOK_DIR "/.positions.txt"
#define MEDIA_FINISHED    (-2) /* media_saved_ms(): heard to the end */

enum { MEDIA_STOPPED = 0, MEDIA_PLAYING = 1, MEDIA_PAUSED = 2 }; /* pda.h's PDA_MEDIA_* */
enum { /* what media_listener_t hears: pda.h's PDA_MEDIA_EV_* */
       MEDIA_EV_STATE = 1, /* playing, paused or stopped */
       MEDIA_EV_TRACK = 2, /* another file of the queue */
       MEDIA_EV_ENDED = 3, /* the queue played to its end */
       MEDIA_EV_ERROR = 4, /* a file could not be played (skipped), or no speaker */
};
typedef void (*media_listener_t)(int ev, int value);

void media_init(void);
void media_listen(media_listener_t fn); /* one: os/pda_media.c */

/* Plays names[index] from from_ms, then the rest. Names are under `dir` (no trailing '/'),
 * copied. `owner`: the app's id ("" for none), `kind`: pda.h's PDA_DOC_* or 0. False if
 * nothing can be played: media_error() says why. */
bool media_play(const char *dir, const char *const *names, int count, int index, uint32_t from_ms,
                const char *owner, int kind);
void media_pause(void);
bool media_resume(void);
void media_stop(void);
bool media_skip(int delta); /* +1 the next, -1 the one before (or this one's start after 3 s) */
bool media_seek(uint32_t ms);
void media_volume_changed(void); /* the "voice.volume" setting */
/* The speed, in percent (os/stretch.h: 50 to 200, the pitch kept): for the queue playing; a
 * new queue starts at 100 (revision 74). */
void media_set_speed(int percent);
int media_speed(void);

int media_state(void);
bool media_playing(void);    /* playing now (the device dozes instead of turning off) */
bool media_has_queue(void);  /* playing or paused */
int media_index(void);
int media_count(void);
const char *media_name(int i);  /* as given */
const char *media_path(void);   /* the one playing, whole */
const char *media_owner(void);
int media_kind(void);
uint32_t media_pos_ms(void);
uint32_t media_len_ms(void);
const media_tags_t *media_now(void); /* the playing file's tags */
const char *media_error(void);

/* Where a podcast was left (ms), MEDIA_FINISHED, or -1 if never played. */
int32_t media_saved_ms(const char *path);

/* From os/aout.c and os/audio.c */
void media_output_room(void);
void media_output_moved(void);
bool media_output_key(int key); /* true: the player took the headphones' button */
void media_other_sound(void);   /* a voice memo or pda_play starts: pause */

#endif
