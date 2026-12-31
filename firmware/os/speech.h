/*
 * speech.h — text read aloud (Reader's Read Aloud): SVOX Pico (third_party/svox-pico,
 * Apache-2.0) speaks English, German, Spanish, French and Italian at 16 kHz, upsampled to the
 * sound output's 48 kHz (os/aout.h). Clear rather than lifelike.
 *
 * The voices are files on the card, two a language, in PDA/voices: <tag>_ta.bin (the text
 * analysis) and <tag>_<speaker>_sg.bin (the sound), as Pico's sources ship them
 * (assets/voices has US English; tools/getvoices.py fetches the others). Opening a voice reads
 * both into the app heap with Pico's working memory: 1.8 to 2.4 MB, which fits the 16 MB
 * board's 4 MB heap. Where the heap is smaller (the 8 MB board's 1.5 MB) the engine's 1 MB and
 * a file go into the Lua arena and the index cache while it reads, so 0.6 to 0.8 MB of the
 * heap is enough (2026-12-30). speech_close() gives it back (an app heap mark: open it after
 * the app's own allocations, close it before releasing them).
 *
 * Text goes in as parts, each with the app's tag (Reader: the part's place in the book).
 * Each part is spoken as a sentence ends. EVT_SPEECH tells the app when a part starts being
 * heard (SPEECH_EV_NOW, ctl.value = its tag), when everything queued has been heard
 * (SPEECH_EV_DONE) and when the sound stopped by itself (SPEECH_EV_STOPPED: the output went,
 * an alarm or a call). While it speaks the device stays on. Untested on hardware.
 *
 * Words (2026-12-29): a mark goes before each word of a part (Pico's <mark>, which our hook in
 * third_party/svox-pico/picodata.c reports as it reaches the sound), so the word heard now is
 * known: speech_word(), and SPEECH_EV_WORD (ctl.value = the part's tag) as it changes once
 * speech_words(true). A word is what lies between spaces, without the punctuation around it.
 */
#ifndef PDA_OS_SPEECH_H
#define PDA_OS_SPEECH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/evt.h"

#define SPEECH_DIR    "/sd/PDA/voices"
#define SPEECH_VOICES 7  /* Pico's six languages, and Japanese (os/speech_ja.c) */
#define SPEECH_PART   480 /* longest part, in bytes */

enum { SPEECH_EV_NOW = 1, SPEECH_EV_DONE, SPEECH_EV_STOPPED, SPEECH_EV_WORD,
       SPEECH_EV_CLOSED /* speech_open_aside's listener only: the voice was closed */ };

typedef enum {
    SPEECH_OK = 0,
    SPEECH_NO_VOICE,  /* its files are not on the card */
    SPEECH_NO_MEMORY, /* the app heap is too small */
    SPEECH_BAD_VOICE, /* Pico refused the files */
    SPEECH_NO_OUTPUT, /* no speaker, headphones or Bluetooth to play on */
    SPEECH_BUSY,      /* speech_bench: a voice is open */
} speech_err_t;

/* The voices on the card ("en-US", "de-DE"...), at most `max`; their count. */
int speech_voices(const char **tags, int max);
/* A voice's name as the user sees it ("English (US)"): a constant, for tr(). */
const char *speech_voice_name(const char *tag);
/* The voice for the user's languages (os/lang.h's order), among those on the card; NULL if
 * none. */
const char *speech_voice_for_user(void);

/* Loads a voice (speech_err_t). Opening another closes the first. */
int speech_open(const char *tag);
/* The same, its memory one block from alloc_fn, given back to free_fn on close (a card app's
 * pda_malloc / pda_free, pda.h revision 75: closing frees it whatever the app took since). */
int speech_open_in(const char *tag, void *(*alloc_fn)(size_t), void (*free_fn)(void *));
/* The screen reader's (os/screenrd.c): opened beside the app, in memory lent while it speaks
 * before any from alloc_fn, and its news goes to `listen` rather than to the app. An app that
 * opens a voice closes it (listen hears SPEECH_EV_CLOSED). */
int speech_open_aside(const char *tag, void *(*alloc_fn)(size_t), void (*free_fn)(void *),
                      void (*listen)(int ev, uint32_t value));
bool speech_is_aside(void); /* the voice open is the screen reader's */
bool speech_in_app_memory(void); /* some of the open voice is in the app's memory */
/* The screen reader says text, in place of what it was saying: in its own voice, or in an
 * app's while that is quiet (its news to `listen` until said, then the app has it as before;
 * the app's speech_say or speech_stop takes it back at once). False if there is no voice, or
 * the app's is busy. */
bool speech_aside_say(const char *text, int len, void (*listen)(int ev, uint32_t value));
/* Stops what the screen reader is saying. */
void speech_aside_quiet(void);
void speech_close(void);
bool speech_is_open(void);
const char *speech_err_text(int err); /* a constant, for tr() */

/* Queues a part (UTF-8, cut to SPEECH_PART); false when the queue is full (wait for
 * SPEECH_EV_NOW). Starts the sound if it was quiet. */
bool speech_say(const char *text, int len, uint32_t tag);
/* Parts queued and not yet heard (the one playing included). */
int speech_queued(void);
/* Drops what is queued and stops the sound; the voice stays open. */
void speech_stop(void);
/* Queued text or sound still to be heard. */
bool speech_busy(void);
/* SPEECH_EV_WORD wanted (off when opened). */
void speech_words(bool on);
/* The word heard now: its part's tag, its place and length in bytes in the text given to
 * speech_say. False if none (between parts, stopped). */
bool speech_word(uint32_t *tag, int *at, int *len);
/* Speed in percent of normal, 50 to 200 (the setting "speech.speed", 100). */
void speech_set_speed(int pct);

/* Memory lent to the voice is wanted back (a Lua app starting): the voice closes, and the app
 * reading hears SPEECH_EV_STOPPED. */
void speech_reclaim(void);
/* speech_pal.c: Pico's memory protection hook asks for its blocks here. */
void *speech_big_alloc(size_t size);

/* Bring-up (the console's `bringup`, docs/bringup.md): how long a voice (NULL: the user's)
 * takes to open, and to make a sentence's sound without playing it, against the sound's
 * length. Only with no voice open (SPEECH_BUSY); call it from the OS's own task. */
typedef struct {
    char tag[8];
    uint32_t open_ms;  /* reading both files from the card and starting Pico */
    uint32_t make_ms;  /* making the sentence's sound */
    uint32_t sound_ms; /* the sound's length: make_ms / sound_ms under 1 keeps up */
    uint32_t app_kb;   /* the voice's files and engine in the app's memory (0: all lent) */
    bool lent;         /* the Lua arena or index cache lent to it */
    uint32_t peak_kb;  /* Japanese: the most of its memory used (the voice and a run's work) */
} speech_bench_t;
int speech_bench(const char *tag, speech_bench_t *out);

/* The OS loop: work to do (synthesis, the sound's end), and how soon (-1: nothing). */
int32_t speech_wait_ms(void);
void speech_tick(void);
/* aout.c: the output has room / moved to another output. */
void speech_output_room(void);
void speech_output_moved(void);

#endif
