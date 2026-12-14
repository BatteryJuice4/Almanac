/*
 * sketch_ink.h — Sketch Pad's inks. The screens have 2 or 8 colors, so an ink is a pattern of
 * them: a gray is more or fewer black dots among white ones, orange is red and yellow in turn.
 * The pattern goes with the place on the canvas, so strokes that cross stay even, and the file
 * (sketch_db.h) holds plain pixels as before.
 * The first nine go from black over seven grays to white, for every screen; on a color screen
 * nine hues follow, dark, full and light.
 */
#ifndef PDA_APP_SKETCH_INK_H
#define PDA_APP_SKETCH_INK_H

#include "ui/color.h"

#define SKETCH_INK_ACROSS 9 /* grays, and hues */
#define SKETCH_INK_WHITE  8

static inline int sketch_ink_count(bool color)
{
    return color ? 4 * SKETCH_INK_ACROSS : SKETCH_INK_ACROSS;
}

/* The ink's color at a place. It repeats every 4 pixels each way. */
static inline ui_color_t sketch_ink_at(int ink, int x, int y)
{
    static const uint8_t order[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    enum { K = UI_BLACK, R = UI_RED, G = UI_GREEN, B = UI_BLUE, C = UI_CYAN, M = UI_MAGENTA, Y = UI_YELLOW, W = UI_WHITE };
    /* red, orange, yellow, green, cyan, blue, purple, pink, brown: dark, full, light */
    static const uint8_t hue[3][SKETCH_INK_ACROSS][4] = {
        {{R, K, K, R}, {R, Y, K, R}, {Y, K, K, Y}, {G, K, K, G}, {C, K, K, C}, {B, K, K, B}, {B, K, K, M}, {M, K, K, M}, {R, K, K, K}},
        {{R, R, R, R}, {R, Y, Y, R}, {Y, Y, Y, Y}, {G, G, G, G}, {C, C, C, C}, {B, B, B, B}, {B, M, M, B}, {M, M, M, M}, {R, K, K, Y}},
        {{R, W, W, R}, {R, W, W, Y}, {Y, W, W, Y}, {G, W, W, G}, {C, W, W, C}, {B, W, W, B}, {B, W, W, M}, {M, W, W, M}, {R, Y, K, W}},
    };
    if (ink < SKETCH_INK_ACROSS) {
        return order[y & 3][x & 3] < 16 - 2 * ink ? UI_BLACK : UI_WHITE;
    }
    ink -= SKETCH_INK_ACROSS;
    return hue[ink / SKETCH_INK_ACROSS][ink % SKETCH_INK_ACROSS][(y & 1) * 2 + (x & 1)];
}

#endif
