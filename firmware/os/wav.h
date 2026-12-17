/*
 * wav.h — WAV files for voice memos (docs/audio.md): written as IMA ADPCM, mono, in
 * ADPCM_BLOCK-byte blocks (os/adpcm.h) with a fixed WAV_HDR-byte header (RIFF, "fmt " of
 * 20 bytes, "fact" with the sample count, "data"); read back from any WAV that is IMA
 * ADPCM or 16-bit PCM, mono.
 *
 * Recording appends whole blocks and then patches the header's sizes in place
 * (HAL_FS_UPDATE), so after a power cut the file is valid up to the last append;
 * wav_repair() fixes a header that a cut left behind (sizes from the file's length).
 */
#ifndef PDA_OS_WAV_H
#define PDA_OS_WAV_H

#include <stdbool.h>
#include <stdint.h>

#define WAV_HDR     60
#define WAV_FMT_PCM 0x0001
#define WAV_FMT_IMA 0x0011

typedef struct {
    uint16_t format; /* WAV_FMT_* */
    uint16_t channels;
    uint32_t rate;     /* samples a second */
    uint16_t align;    /* bytes a block (IMA) or a sample frame (PCM) */
    uint16_t bits;     /* 4 (IMA) or 16 (PCM) */
    uint32_t data_off; /* where the samples start */
    uint32_t data_len; /* their bytes (clamped to what the file holds) */
    uint32_t samples;  /* in all */
} wav_info_t;

/* Our header for data_len bytes of ADPCM_BLOCK-byte blocks (the last may be shorter). */
void wav_header(uint8_t out[WAV_HDR], uint32_t rate, uint32_t data_len);

/* A new, empty recording (replaces any file there). Returns 0 or a HAL_FS_E* code. */
int wav_create(const char *path, uint32_t rate);
/* Appends whole blocks (len bytes) and patches the header. Returns 0 or HAL_FS_E*. */
int wav_append(const char *path, const uint8_t *data, int len);
/* Sets the header's sizes from the file's length (after a power cut). 0 or HAL_FS_E*. */
int wav_repair(const char *path);

/* Reads a WAV file's format. False if it is not a WAV this code can play (mono IMA ADPCM
 * or 16-bit PCM). */
bool wav_info(const char *path, wav_info_t *out);
/* The same, also taking 16-bit PCM in stereo (the music player, os/media_dec.h). */
bool wav_info_music(const char *path, wav_info_t *out);
/* Its length in milliseconds. */
uint32_t wav_ms(const wav_info_t *w);

#endif
