/*
 * speech_ja_alloc.h — put first in every file of Open JTalk and hts_engine as they are built
 * here (firmware/speech.cmake's -include): their malloc, calloc, realloc, free and strdup go to
 * the Japanese voice's own memory (os/speech_ja.c's allocator, in the block the voice was given),
 * never to the C library's heap, which the device keeps small.
 *
 * PDA_HTS_FLOAT (the device's build): hts_engine computes in float, not double. The RP2350's
 * processor has a float unit but none for double, which it would do in software many times
 * slower; and the work of a piece (its parameters) takes half the memory. On the PC the
 * simulator keeps double, so its sound is the same as Open JTalk's to the sample
 * (tests/unit/test_speech_ja.c); in float it differs a little, not to the ear.
 * os/speech_ja.c includes hts_engine's headers the same way.
 */
#ifndef PDA_OS_SPEECH_JA_ALLOC_H
#define PDA_OS_SPEECH_JA_ALLOC_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef PDA_HTS_FLOAT
#define double    float
#define exp(x)    expf(x)
#define log(x)    logf(x)
#define sqrt(x)   sqrtf(x)
#define pow(x, y) powf((x), (y))
#define cos(x)    cosf(x)
#define sin(x)    sinf(x)
#define fabs(x)   fabsf(x)
#endif

void *speech_ja_malloc(size_t n);
void *speech_ja_calloc(size_t n, size_t m);
void *speech_ja_realloc(void *p, size_t n);
void speech_ja_free(void *p);
char *speech_ja_strdup(const char *s);

#define malloc(n)     speech_ja_malloc(n)
#define calloc(n, m)  speech_ja_calloc((n), (m))
#define realloc(p, n) speech_ja_realloc((p), (n))
#define free(p)       speech_ja_free(p)
#define strdup(s)     speech_ja_strdup(s)

#endif
