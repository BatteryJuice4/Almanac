#include "ui/stroke.h"

#include <math.h>
#include <stdlib.h>

#define NPTS     32
#define RAW_MAX  96
#define TAP_LEN  6     /* pixels: shorter strokes are taps */
#define LINE_MIN 12    /* pixels: shorter straight strokes are taps too */
#define STRAIGHT 0.9f  /* chord / length above this: a straight line */
#define ACCEPT   0.17f /* mean distance (stroke scaled to 1) above this: no match */

#define TURNS     5
#define TURN_COST 0.005f /* a turned match must be a little better to win */

static const float s_turn_deg[TURNS] = {0, -8, 8, -16, 16};

/* Where a shape counts: the letters of an alphabet, the numbers half, or both. */
enum {
    A_LETTERS = 1, /* Latin */
    A_NUMBERS = 2,
    A_GREEK = 4,
    A_CYR = 8,
    A_GESTURE = A_LETTERS | A_GREEK | A_CYR, /* the letters half, whatever the alphabet */
    A_BOTH = A_GESTURE | A_NUMBERS,
};

typedef struct {
    int16_t ch;
    uint8_t area;
    uint8_t chart; /* shown in the help chart (the first shape of each character) */
    const char *path;
} shape_t;

/*
 * Paths in a 100 x 100 box, y down. "M x y" starts, "L x y" draws a line, and
 * "E cx cy rx ry a0 a1" draws an elliptical arc from angle a0 to a1 in degrees
 * (0 = right, 90 = down; increasing = clockwise on screen). Each segment starts where the
 * last one ended.
 */
static ui_alphabet_t s_alpha = UI_ALPHA_LATIN;

static const shape_t s_shapes[] = {
    {'a', A_LETTERS, 1, "E 42 55 30 36 -15 -375 L 72 100"},
    {'b', A_LETTERS, 1, "M 22 0 L 22 100 L 22 70 E 48 72 26 27 180 500"},
    {'c', A_LETTERS, 1, "E 55 50 40 48 -40 -320"},
    {'d', A_LETTERS, 1, "E 40 62 28 34 -5 -365 L 70 0 L 70 100"},
    {'e', A_LETTERS, 1, "M 15 55 L 85 55 E 50 55 35 42 0 -310"},
    {'f', A_LETTERS, 1, "E 70 25 22 22 -20 -180 L 48 100"},
    {'g', A_LETTERS, 1, "E 42 32 28 30 -15 -375 L 70 82 E 48 82 22 18 0 170"},
    {'h', A_LETTERS, 1, "M 20 0 L 20 100 L 20 62 E 50 62 30 26 180 360 L 80 100"},
    {'i', A_LETTERS, 1, "M 50 0 L 50 100"},
    {'j', A_LETTERS, 1, "M 62 0 L 62 72 E 40 72 22 26 0 170"},
    {'k', A_LETTERS, 1, "M 22 0 L 22 100 L 22 62 L 78 22 L 30 58 L 85 100"},
    {'l', A_LETTERS, 1, "M 20 95 L 55 40 L 68 15 L 60 2 L 48 8 L 44 40 L 44 100"},
    {'m', A_LETTERS, 1,
     "M 10 100 L 10 35 E 30 45 20 20 180 360 L 50 100 L 50 45 E 70 45 20 20 180 360 L 90 100"},
    {'n', A_LETTERS, 1, "M 20 100 L 20 35 E 50 50 30 25 180 360 L 80 100"},
    {'o', A_LETTERS, 1, "E 50 50 40 48 -90 -450"},
    {'o', A_LETTERS, 0, "E 50 50 40 48 -90 270"},
    {'p', A_LETTERS, 1, "M 22 20 L 22 100 L 22 42 E 47 42 25 24 180 500"},
    {'q', A_LETTERS, 1, "E 45 35 30 32 -15 -375 L 74 100 L 92 86"},
    {'r', A_LETTERS, 1, "M 25 100 L 25 30 E 52 42 27 18 180 310"},
    {'s', A_LETTERS, 1, "E 50 27 30 23 -20 -270 E 50 73 30 23 -90 160"},
    {'t', A_LETTERS, 1, "M 32 0 L 32 78 E 54 78 22 22 180 20"},
    {'t', A_LETTERS, 0, "M 30 0 L 30 100 L 85 100"},
    {'u', A_LETTERS, 1, "M 15 0 L 15 60 E 45 60 30 38 180 0 L 75 0 L 75 100"},
    {'v', A_LETTERS, 1, "M 10 0 L 50 100 L 90 0"},
    {'w', A_LETTERS, 1, "M 5 0 L 27 100 L 50 35 L 73 100 L 95 0"},
    {'x', A_LETTERS, 1, "M 10 0 L 90 100 L 90 0 L 10 100"},
    {'y', A_LETTERS, 1, "M 10 0 L 50 50 L 90 0 L 30 130"},
    {'z', A_LETTERS, 1, "M 10 0 L 90 0 L 10 100 L 90 100"},
    /* Greek (only while writing Greek) */
    {0x3B1, A_GREEK, 1, "E 45 50 32 40 -30 -370 L 95 100"},                              /* α */
    {0x3B2, A_GREEK, 1, "M 25 130 L 25 25 E 47 25 22 22 180 450 E 47 72 28 25 -90 150"}, /* β */
    {0x3B3, A_GREEK, 1, "M 5 5 L 48 80 E 48 105 10 25 -90 270 L 90 5"},                  /* γ */
    {0x3B4, A_GREEK, 1, "M 75 5 L 40 5 L 35 20 L 60 40 E 50 70 32 30 -70 -430"},         /* δ */
    {0x3B5, A_GREEK, 1, "E 55 27 30 22 -30 -270 E 55 73 32 25 -90 -330"},                /* ε */
    {0x3B6, A_GREEK, 1, "M 25 0 L 80 0 L 25 55 L 30 85 L 70 90 L 65 125"},               /* ζ */
    {0x3B7, A_GREEK, 1, "M 20 30 L 20 100 L 20 50 E 50 50 30 22 180 360 L 80 135"},      /* η */
    {0x3B8, A_GREEK, 1, "M 20 50 L 80 50 E 50 50 30 48 0 -360"},                         /* θ */
    {0x3B9, A_GREEK, 1, "M 50 0 L 50 100"},                                              /* ι */
    {0x3BA, A_GREEK, 1, "M 25 25 L 25 100 L 25 65 L 75 25 L 35 62 L 80 100"},            /* κ */
    {0x3BB, A_GREEK, 1, "M 15 0 L 85 100 L 50 50 L 15 100"},                             /* λ */
    {0x3BC, A_GREEK, 1, "M 20 130 L 20 0 L 20 65 E 45 65 25 35 180 0 L 70 0 L 70 100"},  /* μ */
    {0x3BD, A_GREEK, 1, "M 5 15 L 20 0 L 32 100 L 92 5"},                                /* ν */
    {0x3BE, A_GREEK, 1,
     "M 25 0 L 75 0 L 35 15 L 35 40 L 70 45 L 35 55 L 30 85 L 70 95 L 60 130"},         /* ξ */
    {0x3BF, A_GREEK, 1, "E 50 50 40 48 -90 -450"},                                      /* ο */
    {0x3C0, A_GREEK, 1, "M 30 100 L 30 15 L 75 15 L 75 100"},                           /* π */
    {0x3C1, A_GREEK, 1, "M 25 130 L 25 50 E 50 50 25 30 180 540"},                      /* ρ */
    {0x3C3, A_GREEK, 1, "M 95 20 L 50 20 E 50 60 32 40 -90 -450"},                      /* σ */
    {0x3C2, A_GREEK, 1, "E 55 40 35 35 -60 -180 L 30 80 L 60 95 L 55 130"},             /* ς */
    {0x3C4, A_GREEK, 1, "M 5 20 L 95 20 L 55 20 L 55 85 L 75 100"},                     /* τ */
    {0x3C5, A_GREEK, 1, "M 15 0 L 15 65 E 50 65 35 35 180 0 L 85 0"},                   /* υ */
    {0x3C6, A_GREEK, 1, "M 50 130 L 50 0 L 50 32 E 50 60 38 28 -90 270"},               /* φ */
    {0x3C7, A_GREEK, 1, "M 10 0 L 90 100 L 90 0 L 10 100"},                             /* χ */
    {0x3C8, A_GREEK, 1, "M 10 10 L 12 55 E 50 55 38 28 180 0 L 90 10 L 50 0 L 50 130"}, /* ψ */
    {0x3C9, A_GREEK, 1,
     "M 15 10 L 10 60 L 25 95 L 45 85 L 50 50 L 55 85 L 75 95 L 90 60 L 85 10"}, /* ω */
    {0x3BF, A_GREEK, 0, "E 50 50 40 48 -90 270"}, /* ο, the other way round */
    /* Cyrillic (only while writing Cyrillic); а е о р с у х ѕ ј as in Latin */
    {0x430, A_CYR, 1, "E 42 55 30 36 -15 -375 L 72 100"},                                 /* а */
    {0x431, A_CYR, 1, "M 80 0 L 40 8 L 22 40 L 20 72 E 45 72 25 26 180 540"},             /* б */
    {0x432, A_CYR, 1, "M 25 100 L 25 0 E 42 25 18 25 180 450 E 45 75 25 25 -90 180"},     /* в */
    {0x433, A_CYR, 1, "M 25 100 L 25 15 L 95 15"},                                        /* г */
    {0x434, A_CYR, 1, "E 42 40 28 30 -15 -375 L 70 95 E 50 110 20 15 -40 300"},           /* д */
    {0x435, A_CYR, 1, "M 15 55 L 85 55 E 50 55 35 42 0 -310"},                            /* е */
    {0x436, A_CYR, 1, "M 10 0 L 90 100 L 50 50 L 50 0 L 50 100 L 50 50 L 90 0 L 10 100"}, /* ж */
    {0x437, A_CYR, 1, "E 45 27 30 23 -150 90 E 45 73 32 25 -90 150"},                     /* з */
    {0x438, A_CYR, 1, "M 20 0 L 20 100 L 80 0 L 80 100"},                                 /* и */
    {0x439, A_CYR, 1, "M 35 -20 L 50 -10 L 65 -20 L 20 0 L 20 100 L 80 0 L 80 100"},      /* й */
    {0x43A, A_CYR, 1, "M 25 0 L 25 100 L 25 55 L 75 0 L 35 52 L 80 100"},                 /* к */
    {0x43B, A_CYR, 1, "M 0 90 L 15 100 L 30 80 L 40 30 L 45 0 L 85 0 L 85 100"},          /* л */
    {0x43C, A_CYR, 1, "M 10 100 L 20 0 L 50 70 L 80 0 L 90 100"},                         /* м */
    {0x43D, A_CYR, 1, "M 20 0 L 20 100 L 20 50 L 80 50 L 80 0 L 80 100"},                 /* н */
    {0x43E, A_CYR, 1, "E 50 50 40 48 -90 -450"},                                          /* о */
    {0x43F, A_CYR, 1, "M 20 100 L 20 0 L 80 0 L 80 100"},                                 /* п */
    {0x440, A_CYR, 1, "M 22 20 L 22 100 L 22 42 E 47 42 25 24 180 500"},                  /* р */
    {0x441, A_CYR, 1, "E 55 50 40 48 -40 -320"},                                          /* с */
    {0x442, A_CYR, 1, "M 10 0 L 90 0 L 50 0 L 50 100"},                                   /* т */
    {0x443, A_CYR, 1, "M 10 0 L 50 50 L 90 0 L 30 130"},                                  /* у */
    {0x444, A_CYR, 1, "M 50 130 L 50 -20 L 50 25 E 50 50 38 25 -90 270"},                 /* ф */
    {0x445, A_CYR, 1, "M 10 0 L 90 100 L 90 0 L 10 100"},                                 /* х */
    {0x446, A_CYR, 1, "M 20 0 L 20 100 L 80 100 L 80 0 L 80 100 L 95 125"},               /* ц */
    {0x447, A_CYR, 1, "M 20 0 L 20 40 L 30 55 L 80 55 L 80 0 L 80 100"},                  /* ч */
    {0x448, A_CYR, 1, "M 10 0 L 10 100 L 50 100 L 50 0 L 50 100 L 90 100 L 90 0"},        /* ш */
    {0x449, A_CYR, 1,
     "M 10 0 L 10 100 L 50 100 L 50 0 L 50 100 L 90 100 L 90 0 L 90 100 L 100 125"},         /* щ */
    {0x44A, A_CYR, 1, "M 0 25 L 0 0 L 30 0 L 30 100 L 60 100 E 60 75 28 25 90 -90 L 30 50"}, /* ъ */
    {0x44B, A_CYR, 1,
     "M 15 0 L 15 100 L 40 100 E 40 75 22 25 90 -90 L 15 50 L 85 0 L 85 100"},           /* ы */
    {0x44C, A_CYR, 1, "M 25 0 L 25 100 L 55 100 E 55 75 28 25 90 -90 L 25 50"},          /* ь */
    {0x44D, A_CYR, 1, "E 45 50 40 48 -140 140"},                                         /* э */
    {0x44E, A_CYR, 1, "M 15 0 L 15 100 L 15 50 L 40 50 E 68 50 28 45 180 -180"},         /* ю */
    {0x44F, A_CYR, 1, "M 80 100 L 80 0 L 50 0 E 50 25 28 25 -90 -270 L 80 50 L 20 100"}, /* я */
    {0x456, A_CYR, 1, "M 50 0 L 50 100"},                                                /* і */
    {0x458, A_CYR, 1, "M 62 0 L 62 72 E 40 72 22 26 0 170"},                             /* ј */
    {0x455, A_CYR, 1, "E 50 27 30 23 -20 -270 E 50 73 30 23 -90 160"},                   /* ѕ */
    {0x43E, A_CYR, 0, "E 50 50 40 48 -90 270"},                                          /* о */
    {'0', A_NUMBERS, 1, "E 50 50 35 48 -90 -450"},
    {'0', A_NUMBERS, 0, "E 50 50 35 48 -90 270"},
    {'1', A_NUMBERS, 1, "M 50 0 L 50 100"},
    {'2', A_NUMBERS, 1, "E 50 30 32 28 -160 15 L 12 100 L 90 100"},
    {'3', A_NUMBERS, 1, "E 45 27 30 23 -150 90 E 45 73 32 25 -90 150"},
    {'4', A_NUMBERS, 1, "M 65 0 L 10 65 L 90 65"},
    {'4', A_NUMBERS, 0, "M 65 0 L 10 65 L 90 65 L 70 65 L 70 100"},
    {'5', A_NUMBERS, 1, "M 85 0 L 25 0 L 20 45 E 48 68 32 30 -135 150"},
    {'6', A_NUMBERS, 1,
     "M 65 0 L 40 15 L 25 40 L 20 65 L 28 88 L 50 100 L 72 90 L 78 70 L 65 55 L 45 55 L 25 68"},
    {'7', A_NUMBERS, 1, "M 10 0 L 90 0 L 35 100"},
    {'8', A_NUMBERS, 1,
     "M 70 8 L 50 0 L 28 10 L 28 32 L 50 50 L 75 68 L 72 92 L 50 100 L 28 92 L 25 68 L 50 50 "
     "L 72 32 L 70 8"},
    {'9', A_NUMBERS, 1, "E 45 30 30 28 -15 -375 L 75 100"},
    {' ', A_BOTH, 1, "M 0 50 L 100 50"},
    {'\b', A_BOTH, 1, "M 100 50 L 0 50"},
    {'\n', A_BOTH, 1, "M 100 0 L 100 70 L 0 70"},
    {UI_STROKE_SHIFT, A_GESTURE, 1, "M 50 100 L 50 0"},
    {UI_STROKE_COMMAND, A_BOTH, 1, "M 0 100 L 100 0"},
    {UI_STROKE_ACUTE, A_GESTURE, 1, "M 100 0 L 0 100"},
    {UI_STROKE_GRAVE, A_GESTURE, 1, "M 0 0 L 100 100"},
    {UI_STROKE_CIRCUMFLEX, A_GESTURE, 1, "M 0 100 L 50 0 L 100 100"},
    {UI_STROKE_ACCENT, A_GESTURE, 1, "M 100 100 L 0 0"},
    {'.', A_BOTH, 1, ""}, /* a tap */
};

#define SHAPES ((int)(sizeof(s_shapes) / sizeof(s_shapes[0])))

typedef struct {
    float x, y;
} fpt_t;

void ui_stroke_set_alphabet(ui_alphabet_t a)
{
    s_alpha = a;
}

ui_alphabet_t ui_stroke_alphabet(void)
{
    return s_alpha;
}

/* The area bit of the letters half for the alphabet in use. */
static int letters_area(void)
{
    return s_alpha == UI_ALPHA_GREEK ? A_GREEK : s_alpha == UI_ALPHA_CYRILLIC ? A_CYR : A_LETTERS;
}

/* ---- Paths ----------------------------------------------------------------------------- */

static bool next_num(const char **p, float *v)
{
    char *end;
    *v = strtof(*p, &end);
    if (end == *p) {
        return false;
    }
    *p = end;
    return true;
}

static int path_points(const char *path, fpt_t *out, int cap)
{
    int n = 0;
    const char *p = path;
    while (*p && n < cap) {
        while (*p == ' ') {
            p++;
        }
        char cmd = *p;
        if (!cmd) {
            break;
        }
        p++;
        float a[6];
        int want = cmd == 'E' ? 6 : 2;
        for (int i = 0; i < want; i++) {
            if (!next_num(&p, &a[i])) {
                return n;
            }
        }
        if (cmd == 'E') {
            float step = a[5] >= a[4] ? 10.0f : -10.0f;
            int k = (int)(fabsf(a[5] - a[4]) / 10.0f);
            for (int i = 0; i <= k + 1 && n < cap; i++) {
                float t = i <= k ? a[4] + step * (float)i : a[5];
                float r = t * 3.14159265f / 180.0f;
                out[n++] = (fpt_t){a[0] + a[2] * cosf(r), a[1] + a[3] * sinf(r)};
            }
        } else {
            out[n++] = (fpt_t){a[0], a[1]};
        }
    }
    return n;
}

/* ---- Matching -------------------------------------------------------------------------- */

static float dist(fpt_t a, fpt_t b)
{
    float dx = a.x - b.x, dy = a.y - b.y;
    return sqrtf(dx * dx + dy * dy);
}

static float path_len(const fpt_t *p, int n)
{
    float l = 0;
    for (int i = 1; i < n; i++) {
        l += dist(p[i - 1], p[i]);
    }
    return l;
}

/* NPTS points evenly spaced along the path. */
static void resample(const fpt_t *in, int n, fpt_t *out)
{
    float step = path_len(in, n) / (NPTS - 1);
    int k = 0;
    out[k++] = in[0];
    if (step <= 0) {
        while (k < NPTS) {
            out[k++] = in[0];
        }
        return;
    }
    float acc = 0;
    fpt_t prev = in[0];
    for (int i = 1; i < n && k < NPTS; i++) {
        fpt_t cur = in[i];
        float d = dist(prev, cur);
        while (acc + d >= step && k < NPTS) {
            float t = (step - acc) / d;
            fpt_t q = {prev.x + t * (cur.x - prev.x), prev.y + t * (cur.y - prev.y)};
            out[k++] = q;
            d -= step - acc;
            prev = q;
            acc = 0;
        }
        acc += d;
        prev = cur;
    }
    while (k < NPTS) {
        out[k++] = in[n - 1];
    }
}

/* Uniform scale to a unit box, centroid at the origin. */
static void normalize(fpt_t *p)
{
    float x0 = p[0].x, x1 = p[0].x, y0 = p[0].y, y1 = p[0].y, cx = 0, cy = 0;
    for (int i = 0; i < NPTS; i++) {
        x0 = fminf(x0, p[i].x);
        x1 = fmaxf(x1, p[i].x);
        y0 = fminf(y0, p[i].y);
        y1 = fmaxf(y1, p[i].y);
    }
    float s = fmaxf(x1 - x0, y1 - y0);
    s = s > 0 ? s : 1;
    for (int i = 0; i < NPTS; i++) {
        p[i].x /= s;
        p[i].y /= s;
        cx += p[i].x;
        cy += p[i].y;
    }
    cx /= NPTS;
    cy /= NPTS;
    for (int i = 0; i < NPTS; i++) {
        p[i].x -= cx;
        p[i].y -= cy;
    }
}

static bool shape_points(const shape_t *sh, fpt_t *out)
{
    static fpt_t raw[RAW_MAX];
    int n = path_points(sh->path, raw, RAW_MAX);
    if (n < 2) {
        return false;
    }
    resample(raw, n, out);
    normalize(out);
    return true;
}

int ui_stroke_recognize(const ui_pt_t *pts, int n, bool numbers, int *score)
{
    int ch[2], sc[2];
    int r = ui_stroke_recognize_alts(pts, n, numbers, ch, sc);
    if (score) {
        *score = sc[0];
    }
    return r;
}

int ui_stroke_recognize_alts(const ui_pt_t *pts, int n, bool numbers, int ch[2], int score[2])
{
    ch[0] = ch[1] = UI_STROKE_NONE;
    score[0] = score[1] = 1000000;
    if (score) {
        *score = 1000;
    }
    if (n < 1) {
        return UI_STROKE_NONE;
    }
    /* Taps and straight lines first: their shape alone says little. */
    float len = 0;
    for (int i = 1; i < n; i++) {
        float dx = (float)(pts[i].x - pts[i - 1].x), dy = (float)(pts[i].y - pts[i - 1].y);
        len += sqrtf(dx * dx + dy * dy);
    }
    int dx = pts[n - 1].x - pts[0].x, dy = pts[n - 1].y - pts[0].y;
    float chord = sqrtf((float)(dx * dx + dy * dy));
    if (len < TAP_LEN || (chord < LINE_MIN && len < LINE_MIN)) {
        if (score) {
            *score = 0;
        }
        return '.';
    }
    if (chord / len >= STRAIGHT) {
        int ax = abs(dx), ay = abs(dy);
        int r = UI_STROKE_NONE;
        if (ax >= 2 * ay) {
            r = dx > 0 ? ' ' : '\b';
        } else if (ay >= 2 * ax) {
            int down = s_alpha == UI_ALPHA_GREEK      ? 0x3B9
                       : s_alpha == UI_ALPHA_CYRILLIC ? 0x456
                                                      : 'i';
            r = dy > 0 ? (numbers ? '1' : down) : (numbers ? UI_STROKE_NONE : UI_STROKE_SHIFT);
        } else if (dx > 0 && dy < 0) { /* up and to the right: the command stroke */
            r = UI_STROKE_COMMAND;
        } else if (!numbers) { /* the other diagonals: accents */
            r = dy > 0 ? (dx < 0 ? UI_STROKE_ACUTE : UI_STROKE_GRAVE) : UI_STROKE_ACCENT;
        }
        if (r != UI_STROKE_NONE) {
            if (score) {
                *score = 0;
            }
            return r;
        }
    }
    /* Template match. */
    static fpt_t in[NPTS], raw[RAW_MAX]; /* static: keeps the UI task's stack small */
    int m = 0;
    int stride = (n + RAW_MAX - 1) / RAW_MAX;
    for (int i = 0; i < n && m < RAW_MAX; i += stride) {
        raw[m++] = (fpt_t){(float)pts[i].x, (float)pts[i].y};
    }
    if (raw[m - 1].x != pts[n - 1].x || raw[m - 1].y != pts[n - 1].y) {
        raw[m < RAW_MAX ? m++ : m - 1] = (fpt_t){(float)pts[n - 1].x, (float)pts[n - 1].y};
    }
    resample(raw, m, in);
    normalize(in);
    /* Handwriting leans: also try the stroke turned a little each way. */
    static fpt_t turned[TURNS][NPTS];
    for (int k = 0; k < TURNS; k++) {
        float r = s_turn_deg[k] * 3.14159265f / 180.0f, c = cosf(r), sn = sinf(r);
        for (int i = 0; i < NPTS; i++) {
            turned[k][i] = (fpt_t){in[i].x * c - in[i].y * sn, in[i].x * sn + in[i].y * c};
        }
    }
    int want = numbers ? A_NUMBERS : letters_area();
    float best = 1e9f, second = 1e9f; /* the two best characters (different ones) */
    int best_ch = UI_STROKE_NONE, second_ch = UI_STROKE_NONE;
    for (int s = 0; s < SHAPES; s++) {
        static fpt_t t[NPTS];
        if (!(s_shapes[s].area & want) || !shape_points(&s_shapes[s], t)) {
            continue;
        }
        float d_shape = 1e9f;
        for (int k = 0; k < TURNS; k++) {
            float d = 0;
            for (int i = 0; i < NPTS; i++) {
                d += dist(turned[k][i], t[i]);
            }
            d = d / NPTS + (k ? TURN_COST : 0);
            d_shape = d < d_shape ? d : d_shape;
        }
        int c = s_shapes[s].ch;
        if (d_shape < best) {
            if (c != best_ch) {
                second = best;
                second_ch = best_ch;
            }
            best = d_shape;
            best_ch = c;
        } else if (d_shape < second && c != best_ch) {
            second = d_shape;
            second_ch = c;
        }
    }
    score[0] = (int)(best * 1000.0f);
    score[1] = (int)(second * 1000.0f);
    ch[0] = best <= ACCEPT ? best_ch : UI_STROKE_NONE;
    ch[1] = second <= ACCEPT ? second_ch : UI_STROKE_NONE;
    return ch[0];
}

/* ---- Chart ----------------------------------------------------------------------------- */

/* Whether shape s is in the chart of the alphabet in use. */
static bool charted(int s)
{
    return s_shapes[s].chart && (s_shapes[s].area & (letters_area() | A_NUMBERS));
}

int ui_stroke_count(void)
{
    int n = 0;
    for (int s = 0; s < SHAPES; s++) {
        n += charted(s);
    }
    return n;
}

void ui_stroke_entry(int i, int *ch, bool *numbers)
{
    for (int s = 0; s < SHAPES; s++) {
        if (charted(s) && i-- == 0) {
            *ch = s_shapes[s].ch;
            *numbers = s_shapes[s].area == A_NUMBERS;
            return;
        }
    }
    *ch = UI_STROKE_NONE;
    *numbers = false;
}

int ui_stroke_render(int ch, bool numbers, ui_rect_t r, ui_pt_t *out, int cap)
{
    int want = numbers ? A_NUMBERS : A_GESTURE; /* a letter of any alphabet */
    for (int s = 0; s < SHAPES; s++) {
        const shape_t *sh = &s_shapes[s];
        if (sh->ch != ch || !(sh->area & want)) {
            continue;
        }
        if (!sh->path[0]) {
            if (cap < 1) {
                return 0;
            }
            out[0] = (ui_pt_t){(int16_t)(r.x + r.w / 2), (int16_t)(r.y + r.h / 2)};
            return 1;
        }
        static fpt_t raw[RAW_MAX];
        int n = path_points(sh->path, raw, RAW_MAX);
        float x0 = raw[0].x, x1 = raw[0].x, y0 = raw[0].y, y1 = raw[0].y;
        for (int i = 0; i < n; i++) {
            x0 = fminf(x0, raw[i].x);
            x1 = fmaxf(x1, raw[i].x);
            y0 = fminf(y0, raw[i].y);
            y1 = fmaxf(y1, raw[i].y);
        }
        float sc =
            fminf((float)(r.w - 1) / fmaxf(x1 - x0, 1), (float)(r.h - 1) / fmaxf(y1 - y0, 1));
        float ox = (float)r.x + ((float)(r.w - 1) - (x1 - x0) * sc) / 2;
        float oy = (float)r.y + ((float)(r.h - 1) - (y1 - y0) * sc) / 2;
        int k = 0;
        for (int i = 0; i < n && k < cap; i++) {
            out[k++] = (ui_pt_t){(int16_t)lroundf(ox + (raw[i].x - x0) * sc),
                                 (int16_t)lroundf(oy + (raw[i].y - y0) * sc)};
        }
        return k;
    }
    return 0;
}
