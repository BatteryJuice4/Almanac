/*
 * audmod.h — the audio link's module side (docs/audio.md), with no chip code: it answers
 * the PDA's frames, records from a microphone into numbered ADPCM blocks and plays the
 * blocks the PDA sends, paced by the clock. The audio module's firmware (modules/audio/
 * esp32s3/) gives it the I2S microphone and amplifier; the simulator's audio and camera
 * modules (sim/audio_fake.c, sim/camera_fake.c) give it fakes. No allocation.
 */
#ifndef PDA_AUDMOD_H
#define PDA_AUDMOD_H

#include <stdbool.h>
#include <stdint.h>

#include "os/adpcm.h"
#include "os/aud_proto.h"
#include "os/cam_proto.h"

#define AUDMOD_QUEUE 16 /* blocks waiting to play (4 KB): ~0.5 s at 16 kHz */

typedef struct {
    void (*send)(void *ctx, const uint8_t *frame, int len); /* to the PDA's UART */
    /* n samples from the microphone (it fills pcm; fewer if it has not got them). */
    int (*mic)(void *ctx, int16_t *pcm, int n);
    void (*speaker)(void *ctx, const int16_t *pcm, int n, uint32_t rate); /* plays them */
    void (*power)(void *ctx, bool mic, bool amp); /* the parts in use; both off = idle */
    void *ctx;
} audmod_hw_t;

typedef struct {
    audmod_hw_t hw;
    uint8_t caps;
    const char *name, *firmware;
    cam_rx_t rx;
    uint8_t seq;
    /* Recording */
    bool rec;
    uint8_t gain;
    uint16_t rec_n;
    uint32_t rec_start, rec_blocks;
    adpcm_enc_t enc;
    /* Playing */
    bool play, ending;
    uint8_t volume;
    uint32_t rate;
    uint8_t q[AUDMOD_QUEUE][ADPCM_BLOCK];
    uint16_t qlen[AUDMOD_QUEUE];
    int qhead, qcount;
    uint16_t last, played;
    uint32_t play_at;      /* when the block now playing ends */
    uint32_t play_start;   /* when this run of blocks began (after a gap, afresh) */
    uint32_t play_samples; /* samples in the run so far */
    bool sounding;         /* a block is playing */
} audmod_t;

void audmod_init(audmod_t *m, const audmod_hw_t *hw, uint8_t caps, const char *name,
                 const char *firmware);
/* Bytes from the PDA. */
void audmod_rx(audmod_t *m, const uint8_t *data, int len, uint32_t now);
/* One frame already taken off the wire (by a module that has other messages too): true
 * if it was this link's. */
bool audmod_frame(audmod_t *m, uint8_t type, const uint8_t *p, int len, uint32_t now);
/* Milliseconds until audmod_tick() has work, or -1. */
int32_t audmod_next_ms(const audmod_t *m, uint32_t now);
void audmod_tick(audmod_t *m, uint32_t now);
/* The PDA's power went: everything stops. */
void audmod_reset(audmod_t *m);

#endif
