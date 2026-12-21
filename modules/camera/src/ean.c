/*
 * ean.c — product barcodes from a grey picture (ean.h). Our own code from the symbology's
 * public description (ISO/IEC 15420: guard bars, the L, G and R digit sets, the first digit
 * in the left half's mix of L and G, the check digit).
 *
 * A line becomes runs of bar and space whose widths are measured between sub-pixel edges
 * (the peaks of the grey's slope, which blur does not move). A digit is four runs, seven modules wide; it is matched
 * mostly by its edge-to-similar-edge distances (bar + space, space + bar), which ink spread
 * and blur leave alone, with the widths themselves breaking the two ties (1/7, 2/8).
 * Not reentrant: one static line buffer.
 */
#include "ean.h"

#include <string.h>

/* L digits as (space, bar, space, bar) modules; R digits are the same widths starting with a
 * bar; G digits are L's reversed. */
static const uint8_t k_l[10][4] = {{3, 2, 1, 1}, {2, 2, 2, 1}, {2, 1, 2, 2}, {1, 4, 1, 1}, {1, 1, 3, 2},
                                   {1, 2, 3, 1}, {1, 1, 1, 4}, {1, 3, 1, 2}, {1, 2, 1, 3}, {3, 1, 1, 2}};
/* The first digit from the left half's sets (bit 5 = digit 1 ... bit 0 = digit 6; 1 = G). */
static const uint8_t k_first[10] = {0x00, 0x0B, 0x0D, 0x0E, 0x13, 0x19, 0x1C, 0x15, 0x16, 0x1A};

/* How near a digit's widths must be to a pattern, how near a second must be to count as a
 * choice, and how many such choices one code may have (found by tests/unit/test_ean.c's
 * sweep: the most codes read with none ever read wrong). */
#ifndef EAN_ERR_MAX
#define EAN_ERR_MAX 0.6f
#endif
#ifndef EAN_MARGIN
#define EAN_MARGIN 0.15f
#endif
#ifndef EAN_AMB_MAX
#define EAN_AMB_MAX 1
#endif

static float s_w[EAN_LINE_MAX]; /* the runs' widths */
static uint8_t s_line[EAN_LINE_MAX];

int ean_check_ok(const char *d, int n)
{
    if (n != 8 && n != 13) {
        return 0;
    }
    int sum = 0;
    for (int i = 0; i < n - 1; i++) {
        if (d[i] < '0' || d[i] > '9') {
            return 0;
        }
        /* from the right, leaving out the check digit: weights 3, 1, 3, ... */
        int from_right = n - 2 - i;
        sum += (d[i] - '0') * (from_right % 2 == 0 ? 3 : 1);
    }
    return (10 - sum % 10) % 10 == d[n - 1] - '0';
}

/* The nearest digit to four widths: 0-9 for an L (or R) pattern, 10-19 for G; -1 if none is
 * near enough. `g`: G patterns may match too. *alt gets the second nearest when it is nearly
 * as near (the check digit then chooses), else -1. */
static int digit(const float *w, int g, int *alt)
{
    *alt = -1;
    float s = w[0] + w[1] + w[2] + w[3];
    if (s <= 0) {
        return -1;
    }
    float n[4], e1, e2;
    for (int i = 0; i < 4; i++) {
        n[i] = w[i] * 7.0f / s;
    }
    e1 = n[0] + n[1];
    e2 = n[1] + n[2];
    float best = 1e9f, next = 1e9f;
    int at = -1, second = -1;
    for (int set = 0; set <= g; set++) {
        for (int d = 0; d < 10; d++) {
            float p[4];
            for (int i = 0; i < 4; i++) {
                p[i] = set ? k_l[d][3 - i] : k_l[d][i];
            }
            float a = e1 - (p[0] + p[1]), b = e2 - (p[1] + p[2]);
            float err = a * a + b * b;
            for (int i = 0; i < 4; i++) {
                err += 0.25f * (n[i] - p[i]) * (n[i] - p[i]);
            }
            if (err < best) {
                next = best;
                second = at;
                best = err;
                at = d + 10 * set;
            } else if (err < next) {
                next = err;
                second = d + 10 * set;
            }
        }
    }
    if (best >= EAN_ERR_MAX) {
        return -1;
    }
    if (next < best + EAN_MARGIN && next < EAN_ERR_MAX) {
        *alt = second;
    }
    return at;
}

/* Whether runs k.. are a guard of `n` runs about `u` wide each (a module). */
static int guard(int k, int n, float u)
{
    for (int i = 0; i < n; i++) {
        if (s_w[k + i] < 0.4f * u || s_w[k + i] > 1.9f * u) {
            return 0;
        }
    }
    return 1;
}

static float sum(int k, int n)
{
    float s = 0;
    for (int i = 0; i < n; i++) {
        s += s_w[k + i];
    }
    return s;
}

/* A code starting with the bar at run k (a dark run) of `runs`: EAN-13 or EAN-8. */
static int code_at(int k, int runs, char out[14])
{
    for (int pass = 0; pass < 2; pass++) {
        int digits = pass ? 8 : 13;
        int half = digits == 13 ? 6 : 4;
        int need = 3 + 4 * half + 5 + 4 * half + 3; /* 59 or 43 runs */
        int modules = digits == 13 ? 95 : 67;
        if (k + need > runs) {
            continue;
        }
        float u = sum(k, need) / (float)modules;
        if (!guard(k, 3, u) || !guard(k + 3 + 4 * half, 5, u) || !guard(k + need - 3, 3, u)) {
            continue;
        }
        /* quiet zones: at least three modules of space each side (where the line has them) */
        if (k > 0 && s_w[k - 1] < 3.0f * u) {
            continue;
        }
        if (k + need < runs && s_w[k + need] < 3.0f * u) {
            continue;
        }
        /* each digit's nearest pattern, and a second where it is nearly as near */
        int best[12], alt[12], amb[EAN_AMB_MAX + 1], namb = 0, ok = 1;
        for (int i = 0; i < 2 * half && ok; i++) {
            int left = i < half;
            int run = left ? k + 3 + 4 * i : k + 3 + 4 * half + 5 + 4 * (i - half);
            best[i] = digit(&s_w[run], left && digits == 13, &alt[i]);
            if (best[i] < 0) {
                ok = 0;
            } else if (alt[i] >= 0) {
                if (namb == EAN_AMB_MAX) {
                    ok = 0; /* too unsure to choose */
                } else {
                    amb[namb++] = i;
                }
            }
        }
        if (!ok) {
            continue;
        }
        /* every choice among the unsure digits: exactly one must make a whole, checked code */
        char d[14], found[14];
        int valid = 0;
        for (int pick = 0; pick < (1 << namb); pick++) {
            int v[12], sets = 0;
            for (int i = 0; i < 2 * half; i++) {
                v[i] = best[i];
            }
            for (int j = 0; j < namb; j++) {
                if (pick & (1 << j)) {
                    v[amb[j]] = alt[amb[j]];
                }
            }
            int lead = digits == 13 ? 1 : 0;
            for (int i = 0; i < half; i++) {
                sets = (sets << 1) | (v[i] >= 10);
            }
            for (int i = 0; i < 2 * half; i++) {
                d[lead + i] = (char)('0' + v[i] % 10);
            }
            if (digits == 13) {
                int first = -1;
                for (int f = 0; f < 10; f++) {
                    if (k_first[f] == sets) {
                        first = f;
                    }
                }
                if (first < 0) {
                    continue;
                }
                d[0] = (char)('0' + first);
            } else if (sets != 0) {
                continue;
            }
            d[digits] = '\0';
            if (ean_check_ok(d, digits)) {
                valid++;
                memcpy(found, d, sizeof(found));
            }
        }
        if (valid != 1) {
            continue;
        }
        memcpy(d, found, sizeof(d));
        memcpy(out, d, (size_t)digits + 1);
        return digits;
    }
    return EAN_NONE;
}

int ean_line(const uint8_t *v, int n, char out[14])
{
    if (n < 30 || n > EAN_LINE_MAX) {
        return EAN_NONE;
    }
    /* The edges: peaks of the grey's slope, falling (into a bar) and rising (into a space) in
     * turn, each strong enough against the slopes near it. A peak stays where the edge is
     * however blurred the picture, where a threshold would lose thin spaces. */
    static int16_t d[EAN_LINE_MAX];
    for (int i = 0; i < n; i++) { /* between pixel i and the next */
        d[i] = (int16_t)(i + 1 < n ? v[i + 1] - v[i] : 0);
    }
    int win = n / 16 > 8 ? n / 16 : 8;
    int runs = 0, first_dark = -1;
    float start = 0;
    int last_sign = 0; /* the last edge kept: -1 into a bar, 1 into a space */
    float last_at = 0;
    int last_mag = 0;
    for (int i = 1; i + 1 < n; i++) {
        int sign = d[i] < 0 ? -1 : 1;
        int m = d[i] * sign;
        /* its neighbours count only when they slope the same way */
        int ml = d[i - 1] * sign > 0 ? d[i - 1] * sign : 0, mr = d[i + 1] * sign > 0 ? d[i + 1] * sign : 0;
        if (m < 10 || m < ml || m < mr || m == ml) {
            continue; /* not a peak (of a flat top, only its first pixel counts) */
        }
        int big = 0;
        int a = i - win < 1 ? 1 : i - win, b = i + win >= n ? n - 1 : i + win;
        for (int j = a; j < b; j++) {
            int mj = d[j] < 0 ? -d[j] : d[j];
            big = mj > big ? mj : big;
        }
        if (m * 5 < big) {
            continue; /* weak beside the edges near it */
        }
        /* where the edge is: the middle of its slope (the slopes the same way, 3 pixels each
         * side at most), which blur spreads evenly */
        float wsum = 0, isum = 0;
        for (int j = i - 3; j <= i + 3; j++) {
            if (j < 0 || j >= n - 1) {
                continue;
            }
            int run_ok = 1; /* only the slope joined to the peak */
            for (int t = j < i ? j : i + 1; t < (j < i ? i : j + 1); t++) {
                if (d[t] * sign <= 0) {
                    run_ok = 0;
                }
            }
            if (run_ok && d[j] * sign > 0) {
                wsum += (float)(d[j] * sign);
                isum += (float)(d[j] * sign) * (float)j;
            }
        }
        float at = isum / wsum + 0.5f;
        if (sign == last_sign) {
            if (m > last_mag) { /* two edges the same way: the stronger is the edge */
                last_at = at;
                last_mag = m;
            }
            continue;
        }
        if (last_sign != 0) {
            if (runs < EAN_LINE_MAX) {
                s_w[runs++] = last_at - start;
            }
            if (first_dark < 0 && last_sign < 0) {
                first_dark = runs;
            }
            start = last_at;
        }
        last_sign = sign;
        last_at = at;
        last_mag = m;
    }
    if (last_sign != 0 && runs + 2 <= EAN_LINE_MAX) {
        s_w[runs++] = last_at - start;
        if (first_dark < 0 && last_sign < 0) {
            first_dark = runs;
        }
        s_w[runs++] = (float)n - last_at;
    }
    if (first_dark < 0) {
        return EAN_NONE;
    }
    for (int k = first_dark; k + 43 <= runs; k += 2) { /* bars are every other run */
        int r = code_at(k, runs, out);
        if (r) {
            return r;
        }
    }
    return EAN_NONE;
}

/* A line of the picture into s_line, read forwards or backwards, along a row (y) or a column
 * (x); smoothed ([1 2 1]) if asked, or when every other pixel is taken. Returns its length.
 * Each line is read as it is (sharpest, for a blurred picture) and smoothed (for a noisy one). */
static int take(const uint8_t *g, int w, int h, int stride, int along_row, int at, int back, int smooth)
{
    int len = along_row ? w : h;
    int step = len > EAN_LINE_MAX ? 2 : 1;
    int n = len / step;
    if (n > EAN_LINE_MAX) {
        n = EAN_LINE_MAX;
    }
    for (int i = 0; i < n; i++) {
        int p = (back ? n - 1 - i : i) * step;
        int pa = p > 0 ? p - 1 : p, pb = p + 1 < len ? p + 1 : p;
        const uint8_t *row = along_row ? g + (long)at * stride : g + at;
        long s = along_row ? 1 : stride;
        int val = step == 1 && !smooth ? row[p * s] : (row[pa * s] + 2 * row[p * s] + row[pb * s] + 2) / 4;
        s_line[i] = (uint8_t)val;
    }
    return n;
}

int ean_find(const uint8_t *g, int w, int h, int stride, char out[14])
{
    char seen[4][14];
    int seen_n = 0;
    /* rows first (a code held level), then columns (held upright); each both ways */
    for (int along_row = 1; along_row >= 0; along_row--) {
        int across = along_row ? h : w;
        for (int k = 1; k <= 11; k++) {
            int at = across * k / 12;
            for (int back = 0; back < 4; back++) {
                char d[14];
                int n = take(g, w, h, stride, along_row, at, back & 1, back >> 1);
                int r = ean_line(s_line, n, d);
                if (!r) {
                    continue;
                }
                for (int i = 0; i < seen_n; i++) {
                    if (!strcmp(seen[i], d)) {
                        memcpy(out, d, sizeof(d));
                        return r; /* two lines agree */
                    }
                }
                if (seen_n < 4) {
                    memcpy(seen[seen_n++], d, sizeof(d));
                }
            }
        }
    }
    return EAN_NONE;
}
