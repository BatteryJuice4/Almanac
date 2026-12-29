/*
 * stretch.h — playing faster or slower without changing the pitch (the music player's speed,
 * pda_media_speed): WSOLA. Frames of about 21 ms are taken from the input at the speed's pace,
 * each moved by up to 5 ms to where it best continues the last one (cross-correlation on every
 * fourth sample of the two channels added), windowed (Hann) and added half over half. Voices
 * stay clear from half speed to twice it; music wobbles a little. Stereo 16-bit frames at the
 * file's own rate (8 to 48 kHz), before the output's resampling. No allocation: the state is
 * the caller's (about 14 KB). Untested on hardware.
 */
#ifndef PDA_OS_STRETCH_H
#define PDA_OS_STRETCH_H

#include <stdbool.h>
#include <stdint.h>

#define STRETCH_N_MAX  1024 /* frame, in frames: 21 ms at 48 kHz */
#define STRETCH_IN_MAX 2048 /* input kept: a frame, the longest hop and both searches */
#define STRETCH_MIN    50   /* percent */
#define STRETCH_MAX    200

/* The next input frame into f; false at the input's end. */
typedef bool (*stretch_src_t)(int16_t f[2]);

typedef struct {
    int n, hs, d;   /* frame, the output's hop (n / 2), search range: in frames */
    int speed;      /* percent */
    int16_t in[2 * STRETCH_IN_MAX];
    int in_n;       /* frames held; in[0] is input frame in_base */
    uint32_t in_base;
    uint64_t ana;   /* the next frame's place in the input, 16.16 */
    uint32_t prev;  /* where the last frame was taken from */
    int16_t win[STRETCH_N_MAX];       /* Hann, Q15 */
    int16_t tail[STRETCH_N_MAX];      /* the last frame's second half, windowed (stereo, hs frames) */
    int16_t out[STRETCH_N_MAX];       /* a hop ready (stereo, hs frames) */
    int out_n, out_at;
    bool first, eof, done;
} stretch_t;

/* Starts again (a new file, a seek, a new speed): rate the input's, speed in percent. */
void stretch_reset(stretch_t *t, int rate, int speed);
/* The next output frame; false once the input and the last frame are used up. */
bool stretch_frame(stretch_t *t, int16_t f[2], stretch_src_t src);

#endif
