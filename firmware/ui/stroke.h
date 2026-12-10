/*
 * stroke.h — the single-stroke handwriting recognizer for the silkscreen writing area.
 *
 * Our own stroke set: each letter is written as one stroke shaped like its lowercase
 * form (a loop and a stem for "a", a cursive loop for "l", ...); digits in the right
 * half look like ordinary handwritten digits. Straight lines are editing gestures:
 * right = space, left = backspace, up = shift (one stroke: next letter capital; two:
 * caps lock), down-then-left (like the return key's arrow) = return, and a line up
 * and to the right = command (the next letter runs a menu item). A tap is a period. Right
 * after a letter, accent strokes change it: a line down-left adds an acute, down-right a
 * grave, a caret (up, then down) a circumflex, and a line up-left steps through all of its
 * forms (ë ē ę ... and back to e). The help chart
 * draws each shape with ui_stroke_render().
 *
 * Recognition resamples the stroke to 32 points, scales it uniformly (so a line stays
 * a line) and picks the template with the smallest mean point distance; direction
 * counts, so a stroke drawn backwards is not the same letter. Templates are short path
 * strings turned into points on demand: no tables in RAM.
 */
#ifndef PDA_UI_STROKE_H
#define PDA_UI_STROKE_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/fb.h"

typedef struct {
    int16_t x, y;
} ui_pt_t;

#define UI_STROKE_NONE    0     /* not recognized */
#define UI_STROKE_SHIFT   0x100 /* the shift gesture */
#define UI_STROKE_COMMAND 0x101 /* a straight line up and to the right: a command letter next */
/* Accent strokes, written after a letter (stage 1c): */
#define UI_STROKE_ACUTE      0x102 /* a line down and to the left: é */
#define UI_STROKE_GRAVE      0x103 /* a line down and to the right: è */
#define UI_STROKE_CIRCUMFLEX 0x104 /* up and down, a caret: ê */
#define UI_STROKE_ACCENT     0x105 /* a line up and to the left: the letter's next form */

/*
 * Recognizes one stroke (screen points in drawing order). `numbers` = written in the
 * numbers half. Returns a character ('a'..'z', '0'..'9', ' ', '\b', '\n', '.'),
 * UI_STROKE_SHIFT or UI_STROKE_NONE. `score` (may be NULL) gets the match distance
 * x1000 (0 = perfect).
 */
int ui_stroke_recognize(const ui_pt_t *pts, int n, bool numbers, int *score);

/* The shapes, in chart order. Returns how many; `ch` / `numbers` of entry i. */
int ui_stroke_count(void);
void ui_stroke_entry(int i, int *ch, bool *numbers);

/*
 * Points of the shape for `ch` fitted into `r` (aspect kept, centred), as a writer
 * would draw it. Returns the point count (0 if there is no shape for it).
 */
int ui_stroke_render(int ch, bool numbers, ui_rect_t r, ui_pt_t *out, int cap);

/* The help chart over the app area, until a tap or key (ui/stroke_help.c). */
void ui_stroke_help(void);

#endif /* PDA_UI_STROKE_H */
