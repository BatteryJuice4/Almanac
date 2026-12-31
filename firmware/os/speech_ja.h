/*
 * speech_ja.h — Japanese read aloud (2026-12-31): os/speech.c's second engine, beside SVOX Pico.
 *
 * Open JTalk (third_party/open-jtalk, Modified BSD) turns text into a sequence of sounds with
 * their accents; hts_engine (third_party/hts-engine, Modified BSD) makes the sound from the NIT
 * ATR503 M001 voice (CC BY 3.0) at 16 kHz, as SVOX does, so speech.c plays both the same way.
 * Open JTalk's MeCab is replaced by os/jmorph.c, which reads the 107 MB dictionary from the card.
 *
 * Files in PDA/voices (tools/getvoices.py ja-JP): ja-JP_dic.bin and ja-JP_m001.htsvoice.
 * Memory: about 3.1 MB (sja_need()): the dictionary's cache and lattice (jmorph, 340 KB), the
 * voice (1.45 MB once read) and the work of a run of a piece (up to about 1.3 MB in float).
 *
 * A part is said in pieces cut at Japanese punctuation (、。！？), each turned into sound as a
 * whole: its words (a step per character), its sounds and their lengths and pitch (one go, a
 * few tens of ms for a short piece), then the sound itself, a frame (5 ms of sound) at a time.
 * Untested on hardware: the card's speed and the processor's decide whether it keeps up.
 */
#ifndef PDA_OS_SPEECH_JA_H
#define PDA_OS_SPEECH_JA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SJA_TAG   "ja-JP"
#define SJA_DIC   "ja-JP_dic.bin"
#define SJA_VOICE "ja-JP_m001.htsvoice"
#define SJA_RATE  16000

/* Memory for the voice: the first region holds its state and the dictionary's cache and lattice
 * (sja_base() bytes, together); the rest of it and the other regions hold the voice and the work
 * of a piece, in small pieces, so the regions need not be big nor lie together (the 8 MB board:
 * the app's memory and what the Lua arena and the index cache lend). */
typedef struct {
    void *at;
    size_t size;
} sja_mem_t;

#define SJA_REGIONS 4

/* Bytes that must lie together, in the first region. */
size_t sja_base(void);
/* Bytes in all (the base, the voice and the most work a piece takes). */
size_t sja_need(void);
/* Opens the voice in n regions (8-byte aligned, sja_need() bytes in all, the first at least
 * sja_base()): os/speech.h's speech_err_t. */
int sja_open(const sja_mem_t *mem, int n, const char *dic_path, const char *voice_path);
void sja_close(void);

/* A part to say (UTF-8; copied, at most 600 bytes). piece(at, len) is told as each piece's
 * sound starts being made: its place in the part. */
void sja_say(const char *text, int len, void (*piece)(int at, int len));
/* Makes sound: up to cap samples into out (*got); 1 more to come, 0 the part is all made, -1
 * out of memory: the voice is broken and must be closed. */
int sja_step(int16_t *out, int cap, int *got);
/* Drops the part being said. */
void sja_reset(void);
/* Speed in percent (50 to 200), from the next piece. */
void sja_set_speed(int pct);
/* The most of its memory used so far (bytes), for the bring-up. */
size_t sja_peak(void);
/* Uses at most this much of its memory from the next sja_open (0: all), to test running out. */
void sja_limit(size_t bytes);

#endif
