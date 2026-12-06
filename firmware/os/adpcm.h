/*
 * adpcm.h — IMA ADPCM, 4 bits a sample, in the block layout of WAV files (format 0x0011,
 * "IMA ADPCM"), mono. The algorithm and its two tables are from the IMA Digital Audio
 * Focus and Technical Working Groups' recommendation (1992), which anyone may use.
 *
 * A block of ADPCM_BLOCK bytes holds ADPCM_SAMPLES samples: a 4-byte header (the first
 * sample as int16 little-endian, the step index, 0), then two samples a byte, the low
 * nibble first. Pure code with no allocation: the PDA (os/wav.c, os/audio.c), the
 * simulated modules and the audio module's firmware (modules/audio/) share it.
 */
#ifndef PDA_OS_ADPCM_H
#define PDA_OS_ADPCM_H

#include <stdint.h>

#define ADPCM_BLOCK   256
#define ADPCM_SAMPLES ((ADPCM_BLOCK - 4) * 2 + 1) /* 505 */

typedef struct {
    int8_t index; /* the step index carried from block to block (0..88) */
} adpcm_enc_t;

/* Encodes ADPCM_SAMPLES samples into one ADPCM_BLOCK-byte block. */
void adpcm_encode(adpcm_enc_t *e, const int16_t *pcm, uint8_t *out);

/* Decodes a block of len bytes (a file's last block may be shorter; at least 4) into pcm
 * (room for ADPCM_SAMPLES). Returns the number of samples, or -1 if the block is not
 * valid (too short, a step index over 88). */
int adpcm_decode(const uint8_t *in, int len, int16_t *pcm);

/* The same for a block of any size (WAV files from elsewhere use 512, 1024, 2048...):
 * decodes up to cap samples. Returns how many, or -1. */
int adpcm_decode_n(const uint8_t *in, int len, int16_t *pcm, int cap);

/* Samples in a block of len bytes (0 if under 4). */
int adpcm_samples(int len);

/* The block's loudest sample, 0..100 (a level meter), decoded or from pcm. */
int adpcm_peak(const int16_t *pcm, int n);

#endif
