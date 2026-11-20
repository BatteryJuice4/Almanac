/*
 * silk.h — the silkscreen area below the app area (y 240..399), drawn by the OS.
 *
 * Top row: soft buttons Home, Menu, Calc, Find (they post KEY_HOME etc.). Below: the
 * writing area, split into letters (left) and numbers (right). Strokes written there
 * are read by the recognizer (ui/stroke.h) and typed into the focused field; a stroke
 * from the writing area up into the app area opens the stroke help chart. The "abc" /
 * "123" corners open the on-screen keyboard (ui/kbd.h) in the writing area.
 */
#ifndef PDA_UI_SILK_H
#define PDA_UI_SILK_H

#include "os/evt.h"
#include "ui/fb.h"

/* Writing area geometry (for the recognizer and tests). */
#define UI_SILK_WRITE_X     4
#define UI_SILK_WRITE_Y     278
#define UI_SILK_WRITE_W     232
#define UI_SILK_WRITE_H     118
#define UI_SILK_DIVIDER_X   144 /* letters left of this, numbers right */

void ui_silk_draw(void);

/* Pen events that started on the silkscreen. */
void ui_silk_pen(const evt_t *e);

/* Back to the writing area and no pen tracking (the OS calls this when an app starts). */
void ui_silk_reset(void);

#endif /* PDA_UI_SILK_H */
