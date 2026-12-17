/*
 * media_dec.h — music and podcast files decoded on the PDA (docs/music.md): MP3 (minimp3,
 * CC0), Opus in Ogg (libopus's decoder, BSD-3; our own Ogg page reader) and WAV (16-bit
 * PCM, mono or stereo, or IMA ADPCM). Out come 16-bit stereo frames at the file's own rate;
 * the player (os/media.c) converts them to the output's 48 kHz.
 *
 * A decoder lives in memory the caller gives (media_dec_size() bytes, 8-byte aligned): the
 * player's area in PSRAM. Tags (title, artist, album, track, length) are read without one.
 */
#ifndef PDA_OS_MEDIA_DEC_H
#define PDA_OS_MEDIA_DEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MEDIA_TAG_MAX 96 /* bytes of a title, artist or album with its 0, UTF-8 */

enum { /* pda.h's PDA_MEDIA_FMT_* */
       MEDIA_FMT_NONE = 0,
       MEDIA_FMT_MP3 = 1,
       MEDIA_FMT_OPUS = 2,
       MEDIA_FMT_WAV = 3,
};

typedef struct {
    char title[MEDIA_TAG_MAX];
    char artist[MEDIA_TAG_MAX];
    char album[MEDIA_TAG_MAX];
    int32_t track;     /* its number on the album, 0 if not known */
    int32_t length_ms; /* 0 if not known */
    int32_t format;    /* MEDIA_FMT_* */
} media_tags_t;

typedef struct media_dec media_dec_t;

/* What the file holds, from its first bytes (and its name's ending as a last try). */
int media_format(const char *path);
/* Whether this build can decode it (Opus or MP3 may be left out of a build). */
bool media_format_ok(int format);

size_t media_dec_size(void);
/* NULL if the file can't be read or decoded. */
media_dec_t *media_dec_open(void *mem, size_t size, const char *path);
uint32_t media_dec_rate(const media_dec_t *d);
/* Up to `frames` stereo frames (left, right); 0 at the end, < 0 if the file is damaged. */
int media_dec_read(media_dec_t *d, int16_t *lr, int frames);
bool media_dec_seek(media_dec_t *d, uint32_t ms);
uint32_t media_dec_pos_ms(const media_dec_t *d);
uint32_t media_dec_len_ms(const media_dec_t *d); /* 0 if not known */
void media_dec_close(media_dec_t *d);

/* Tags and length. Fields not in the file are left empty (title: the file's name without
 * its ending). 0, or a HAL_FS_E* code, or -1 if it is not a file this code knows. */
int media_tags(const char *path, media_tags_t *out);

/* Memory for media_tags() to read Opus tags into (MEDIA_DEC_SCRATCH bytes, set by media_init);
 * without it only tags in the first 1 KB of the packet are read. */
#define MEDIA_DEC_SCRATCH 8192
void media_dec_scratch(void *buf, int size);

#endif
