/*
 * adpcm.c — IMA ADPCM (adpcm.h).
 */
#include "os/adpcm.h"

static const int8_t s_index[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

static const int16_t s_step[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,   21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,   73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,  253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,  876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749, 3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493, 10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

static int clamp16(int v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

static int clamp_index(int i)
{
    return i < 0 ? 0 : i > 88 ? 88 : i;
}

/* One sample's nibble; *pred and *index move on exactly as the decoder's will. */
static uint8_t encode_one(int sample, int *pred, int *index)
{
    int step = s_step[*index];
    int diff = sample - *pred;
    uint8_t code = 0;
    if (diff < 0) {
        code = 8;
        diff = -diff;
    }
    int vpdiff = step >> 3;
    if (diff >= step) {
        code |= 4;
        diff -= step;
        vpdiff += step;
    }
    step >>= 1;
    if (diff >= step) {
        code |= 2;
        diff -= step;
        vpdiff += step;
    }
    step >>= 1;
    if (diff >= step) {
        code |= 1;
        vpdiff += step;
    }
    *pred = clamp16(code & 8 ? *pred - vpdiff : *pred + vpdiff);
    *index = clamp_index(*index + s_index[code]);
    return code;
}

static int decode_one(uint8_t code, int *pred, int *index)
{
    int step = s_step[*index];
    int vpdiff = step >> 3;
    if (code & 4) {
        vpdiff += step;
    }
    if (code & 2) {
        vpdiff += step >> 1;
    }
    if (code & 1) {
        vpdiff += step >> 2;
    }
    *pred = clamp16(code & 8 ? *pred - vpdiff : *pred + vpdiff);
    *index = clamp_index(*index + s_index[code]);
    return *pred;
}

void adpcm_encode(adpcm_enc_t *e, const int16_t *pcm, uint8_t *out)
{
    int pred = pcm[0], index = clamp_index(e->index);
    out[0] = (uint8_t)(pred & 0xFF);
    out[1] = (uint8_t)((pred >> 8) & 0xFF);
    out[2] = (uint8_t)index;
    out[3] = 0;
    for (int i = 1, o = 4; i < ADPCM_SAMPLES; i += 2, o++) {
        uint8_t lo = encode_one(pcm[i], &pred, &index);
        uint8_t hi = encode_one(pcm[i + 1], &pred, &index);
        out[o] = (uint8_t)(lo | hi << 4);
    }
    e->index = (int8_t)index;
}

int adpcm_samples(int len)
{
    return len < 4 ? 0 : 1 + (len - 4) * 2;
}

int adpcm_decode_n(const uint8_t *in, int len, int16_t *pcm, int cap)
{
    if (len < 4 || in[2] > 88 || cap < 1) {
        return -1;
    }
    int pred = (int16_t)(in[0] | in[1] << 8), index = in[2];
    int n = 0;
    pcm[n++] = (int16_t)pred;
    for (int o = 4; o < len && n < cap; o++) {
        pcm[n++] = (int16_t)decode_one(in[o] & 0x0F, &pred, &index);
        if (n < cap) {
            pcm[n++] = (int16_t)decode_one(in[o] >> 4, &pred, &index);
        }
    }
    return n;
}

int adpcm_decode(const uint8_t *in, int len, int16_t *pcm)
{
    return adpcm_decode_n(in, len > ADPCM_BLOCK ? ADPCM_BLOCK : len, pcm, ADPCM_SAMPLES);
}

int adpcm_peak(const int16_t *pcm, int n)
{
    int peak = 0;
    for (int i = 0; i < n; i++) {
        int a = pcm[i] < 0 ? -pcm[i] : pcm[i];
        if (a > peak) {
            peak = a;
        }
    }
    return (peak * 100 + 16383) / 32768;
}
