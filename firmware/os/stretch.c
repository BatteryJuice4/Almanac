/*
 * stretch.c — WSOLA time stretching (stretch.h). Untested on hardware.
 */
#include "os/stretch.h"

#include <math.h>
#include <string.h>

void stretch_reset(stretch_t *t, int rate, int speed)
{
    rate = rate < 8000 ? 8000 : rate > 48000 ? 48000 : rate;
    speed = speed < STRETCH_MIN ? STRETCH_MIN : speed > STRETCH_MAX ? STRETCH_MAX : speed;
    int n = (rate / 47) & ~7; /* ~21 ms */
    n = n < 128 ? 128 : n > STRETCH_N_MAX ? STRETCH_N_MAX : n;
    memset(t, 0, sizeof(*t));
    t->n = n;
    t->hs = n / 2;
    t->d = (rate / 200) & ~3; /* 5 ms */
    t->speed = speed;
    t->first = true;
    for (int i = 0; i < n; i++) { /* periodic Hann: two halves overlapped add up to one */
        t->win[i] = (int16_t)lrintf(32767.0f * (0.5f - 0.5f * cosf(6.2831853f * (float)i / (float)n)));
    }
}

/* Input frames up to (not including) `upto` held, as far as the input goes. */
static void fill(stretch_t *t, uint32_t upto, stretch_src_t src)
{
    while (!t->eof && t->in_base + (uint32_t)t->in_n < upto && t->in_n < STRETCH_IN_MAX) {
        int16_t f[2];
        if (!src(f)) {
            t->eof = true;
            break;
        }
        t->in[2 * t->in_n] = f[0];
        t->in[2 * t->in_n + 1] = f[1];
        t->in_n++;
    }
}

/* Lets go of the input before frame `from`. */
static void drop(stretch_t *t, uint32_t from)
{
    if (from <= t->in_base) {
        return;
    }
    uint32_t k = from - t->in_base;
    if (k > (uint32_t)t->in_n) {
        k = (uint32_t)t->in_n;
    }
    memmove(t->in, t->in + 2 * k, sizeof(int16_t) * 2u * (size_t)(t->in_n - (int)k));
    t->in_n -= (int)k;
    t->in_base += k;
}

static inline int32_t sample(const stretch_t *t, uint32_t at, int c)
{
    uint32_t i = at - t->in_base;
    return at < t->in_base || i >= (uint32_t)t->in_n ? 0 : t->in[2 * i + c];
}

static inline int32_t mono(const stretch_t *t, uint32_t at)
{
    return sample(t, at, 0) + sample(t, at, 1);
}

/* Where near `target` (lo .. target + d) a frame best continues the one at `nat`. */
static uint32_t best_place(const stretch_t *t, uint32_t lo, uint32_t target, uint32_t nat)
{
    int step = t->d >= 160 ? 4 : 2;
    uint32_t best = target;
    float best_v = -1e30f;
    for (uint32_t c = lo; c <= target + (uint32_t)t->d; c += (uint32_t)step) {
        float x = 0, e = 1;
        for (int i = 0; i < t->n; i += 4) {
            float a = (float)mono(t, c + (uint32_t)i), b = (float)mono(t, nat + (uint32_t)i);
            x += a * b;
            e += a * a;
        }
        float v = (x < 0 ? -x * x : x * x) / e; /* the correlation's sign times its square */
        if (v > best_v) {
            best_v = v;
            best = c;
        }
    }
    return best;
}

static int16_t clamp16(int32_t v)
{
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

/* The next hop into out[]; false when everything has been given. */
static bool hop(stretch_t *t, stretch_src_t src)
{
    int n = t->n, hs = t->hs;
    uint32_t target = (uint32_t)(t->ana >> 16);
    uint32_t lo = target > (uint32_t)t->d ? target - (uint32_t)t->d : 0;
    uint32_t nat = t->prev + (uint32_t)hs; /* where the last frame would have gone on */
    drop(t, t->first || nat > lo ? lo : nat);
    fill(t, target + (uint32_t)t->d + (uint32_t)n, src);
    if (t->eof && target >= t->in_base + (uint32_t)t->in_n) {
        if (t->done || t->first) { /* (nothing ever came in: nothing goes out) */
            return false;
        }
        memcpy(t->out, t->tail, sizeof(int16_t) * 2u * (size_t)hs); /* the last half frame */
        t->out_n = hs;
        t->out_at = 0;
        t->done = true;
        return true;
    }
    uint32_t at = t->first ? target : best_place(t, lo, target, nat);
    for (int i = 0; i < hs; i++) {
        for (int c = 0; c < 2; c++) {
            int32_t a = sample(t, at + (uint32_t)i, c) * t->win[i] >> 15;
            int32_t b = sample(t, at + (uint32_t)(hs + i), c) * t->win[hs + i] >> 15;
            t->out[2 * i + c] = clamp16(t->tail[2 * i + c] + a);
            t->tail[2 * i + c] = (int16_t)b;
        }
    }
    t->prev = at;
    t->first = false;
    t->ana += ((uint64_t)hs * (uint64_t)t->speed << 16) / 100u;
    t->out_n = hs;
    t->out_at = 0;
    return true;
}

bool stretch_frame(stretch_t *t, int16_t f[2], stretch_src_t src)
{
    if (t->out_at >= t->out_n && !hop(t, src)) {
        return false;
    }
    f[0] = t->out[2 * t->out_at];
    f[1] = t->out[2 * t->out_at + 1];
    t->out_at++;
    return true;
}
