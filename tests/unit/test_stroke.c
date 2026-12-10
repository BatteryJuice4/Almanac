/* test_stroke.c — the handwriting recognizer: every shape, written imperfectly. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test.h"
#include "ui/stroke.h"

#define MAXP 512

static unsigned s_seed = 12345;

static int rnd(int n)
{
    s_seed = s_seed * 1103515245u + 12345u;
    return (int)((s_seed >> 16) % (unsigned)n);
}

/* Densifies like a pen sampled every ~3 px, then distorts. */
static int write_shape(int ch, bool numbers, float sx, float sy, float rot_deg, float shear,
                       int jitter, ui_pt_t *out)
{
    ui_pt_t base[128];
    int n = ui_stroke_render(ch, numbers, (ui_rect_t){0, 0, 60, 70}, base, 128);
    if (n < 2) {
        return n;
    }
    float r = rot_deg * 3.14159265f / 180.0f, c = cosf(r), s = sinf(r);
    int k = 0;
    for (int i = 0; i + 1 < n && k < MAXP - 1; i++) {
        float x0 = base[i].x, y0 = base[i].y, x1 = base[i + 1].x, y1 = base[i + 1].y;
        int steps = (int)(sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)) / 3) + 1;
        for (int j = 0; j < steps && k < MAXP - 1; j++) {
            float t = (float)j / (float)steps;
            float x = (x0 + t * (x1 - x0) - 30) * sx, y = (y0 + t * (y1 - y0) - 35) * sy;
            x += shear * y;
            float xr = x * c - y * s, yr = x * s + y * c;
            out[k].x = (int16_t)(100 + xr + (jitter ? rnd(2 * jitter + 1) - jitter : 0));
            out[k].y = (int16_t)(330 + yr + (jitter ? rnd(2 * jitter + 1) - jitter : 0));
            k++;
        }
    }
    out[k++] = (ui_pt_t){(int16_t)(100 + ((base[n - 1].x - 30) * sx + shear * (base[n - 1].y - 35) * sy) * c -
                                   (base[n - 1].y - 35) * sy * s),
                         (int16_t)(330 + ((base[n - 1].x - 30) * sx) * s + (base[n - 1].y - 35) * sy * c)};
    return k;
}

static const char *name(int ch)
{
    static char bufs[2][8];
    static int which;
    char *b = bufs[which ^= 1];
    if (ch == ' ') return "space";
    if (ch == '\b') return "bksp";
    if (ch == '\n') return "return";
    if (ch == UI_STROKE_SHIFT) return "shift";
    if (ch == UI_STROKE_COMMAND) return "command";
    if (ch == UI_STROKE_NONE) return "none";
    if (ch == UI_STROKE_ACUTE || ch == UI_STROKE_GRAVE || ch == UI_STROKE_CIRCUMFLEX ||
        ch == UI_STROKE_ACCENT) {
        return ch == UI_STROKE_ACUTE ? "acute" : ch == UI_STROKE_GRAVE ? "grave"
                                             : ch == UI_STROKE_CIRCUMFLEX ? "circ" : "accent";
    }
    if (ch < 0x80) {
        snprintf(b, 8, "%c", ch);
    } else { /* UTF-8 */
        b[0] = (char)(0xC0 | (ch >> 6));
        b[1] = (char)(0x80 | (ch & 0x3F));
        b[2] = 0;
    }
    return b;
}

/* The runner-up: a stroke between t and f reads as t, with f a close second. */
static void test_alts(void)
{
    static const int16_t xy[] = {69, 305, 68, 306, 65, 307, 62, 310, 60, 313, 57, 318,
                                 55, 324, 55, 330, 55, 336, 55, 342, 56, 348, 57, 353,
                                 60, 358, 63, 361, 66, 363, 69, 364, 70, 364};
    ui_pt_t p[17];
    for (int i = 0; i < 17; i++) {
        p[i] = (ui_pt_t){xy[2 * i], xy[2 * i + 1]};
    }
    ui_stroke_set_alphabet(UI_ALPHA_LATIN);
    int ch[2], sc[2], one;
    CHECK_EQ(ui_stroke_recognize_alts(p, 17, false, ch, sc), 't');
    CHECK_EQ(ch[1], 'f');
    CHECK(sc[0] <= sc[1] && sc[1] - sc[0] <= 20);
    CHECK_EQ(ui_stroke_recognize(p, 17, false, &one), 't');
    CHECK_EQ(one, sc[0]);
}

int main(void)
{
    test_alts();
    static ui_pt_t pts[MAXP];
    const float scales[][2] = {{1, 1}, {0.7f, 1}, {1, 0.75f}, {1.3f, 1}, {0.5f, 0.5f}};
    const float rots[] = {0, -12, 12};
    const float shears[] = {0, 0.2f, -0.15f};
    static const char *const alpha_name[] = {"Latin", "Greek", "Cyrillic"};
    for (int al = UI_ALPHA_LATIN; al <= UI_ALPHA_CYRILLIC; al++) {
    ui_stroke_set_alphabet((ui_alphabet_t)al);
    int total = 0, bad = 0, worst = 0;
    for (int i = 0; i < ui_stroke_count(); i++) {
        int ch;
        bool num;
        ui_stroke_entry(i, &ch, &num);
        int fails = 0, tries = 0;
        int got_bad = 0;
        /* The diagonal lines (command, accents) are read by their angle alone: squashed or
         * sheared they become other lines, by design. They must be right when scaled
         * evenly and turned up to 12 degrees. */
        bool diagonal = ch == UI_STROKE_COMMAND || ch == UI_STROKE_ACUTE ||
                        ch == UI_STROKE_GRAVE || ch == UI_STROKE_ACCENT;
        for (size_t a = 0; a < sizeof(scales) / sizeof(scales[0]); a++) {
            for (size_t b = 0; b < sizeof(rots) / sizeof(rots[0]); b++) {
                for (size_t sh = 0; sh < sizeof(shears) / sizeof(shears[0]); sh++) {
                    if (diagonal && (scales[a][0] != scales[a][1] || sh != 0)) {
                        continue;
                    }
                    int n = write_shape(ch, num, scales[a][0], scales[a][1], rots[b], shears[sh],
                                        1, pts);
                    int score;
                    int got = ui_stroke_recognize(pts, n, num, &score);
                    tries++;
                    if (got != ch) {
                        fails++;
                        got_bad = got;
                        if (getenv("STROKE_DEBUG")) {
                            printf("    %s -> %s score %d (sx %.2f sy %.2f rot %.0f sh %.2f)\n",
                                   name(ch), name(got), score, scales[a][0], scales[a][1],
                                   rots[b], shears[sh]);
                        }
                    } else if (score > worst) {
                        worst = score;
                    }
                }
            }
        }
        total += tries;
        bad += fails;
        if (fails) {
            printf("  %-6s %2d/%d wrong (e.g. %s)\n", name(ch), fails, tries, name(got_bad));
        }
    }
    printf("%s: %d of %d distorted strokes wrong; worst accepted score %d\n", alpha_name[al], bad,
           total, worst);
    CHECK(bad * 100 <= total); /* at most 1% wrong under heavy distortion */

    /* Undistorted shapes are always right, in their own half only. */
    for (int i = 0; i < ui_stroke_count(); i++) {
        int ch;
        bool num;
        ui_stroke_entry(i, &ch, &num);
        int n = write_shape(ch, num, 1, 1, 0, 0, 0, pts);
        CHECK_EQ(ui_stroke_recognize(pts, n, num, NULL), ch);
    }
    }
    /* The line down is the alphabet's i. */
    ui_pt_t line[] = {{60, 300}, {61, 380}};
    ui_stroke_set_alphabet(UI_ALPHA_GREEK);
    CHECK_EQ(ui_stroke_recognize(line, 2, false, NULL), 0x3B9);
    ui_stroke_set_alphabet(UI_ALPHA_CYRILLIC);
    CHECK_EQ(ui_stroke_recognize(line, 2, false, NULL), 0x456);
    CHECK_EQ(ui_stroke_count() > 40, true); /* 35 letters, the digits, the gestures */
    ui_stroke_set_alphabet(UI_ALPHA_LATIN);
    /* Gestures. */
    ui_pt_t tap[] = {{100, 300}, {101, 301}};
    CHECK_EQ(ui_stroke_recognize(tap, 2, false, NULL), '.');
    ui_pt_t right[] = {{40, 300}, {80, 302}, {120, 301}};
    CHECK_EQ(ui_stroke_recognize(right, 3, false, NULL), ' ');
    CHECK_EQ(ui_stroke_recognize(right, 3, true, NULL), ' ');
    ui_pt_t left[] = {{120, 300}, {40, 304}};
    CHECK_EQ(ui_stroke_recognize(left, 2, true, NULL), '\b');
    ui_pt_t up[] = {{60, 380}, {62, 300}};
    CHECK_EQ(ui_stroke_recognize(up, 2, false, NULL), UI_STROKE_SHIFT);
    CHECK_EQ(ui_stroke_recognize(up, 2, true, NULL), UI_STROKE_NONE);
    ui_pt_t down[] = {{60, 300}, {61, 380}};
    CHECK_EQ(ui_stroke_recognize(down, 2, false, NULL), 'i');
    CHECK_EQ(ui_stroke_recognize(down, 2, true, NULL), '1');
    /* A scribble is not a letter. */
    ui_pt_t zig[] = {{40, 300}, {90, 390}, {45, 310}, {95, 380}, {42, 305}, {92, 395},
                     {48, 300}, {60, 330}, {100, 290}, {40, 380}};
    CHECK_EQ(ui_stroke_recognize(zig, 10, false, NULL), UI_STROKE_NONE);
    TEST_MAIN_END();
}
