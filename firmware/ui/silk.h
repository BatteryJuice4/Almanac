/*
 * silk.h — the silkscreen area below the app area (y 240..399), drawn by the OS.
 *
 * Top row: soft buttons Home, Menu, Calc, Find (they post KEY_HOME etc.). Below: the
 * writing area, split into letters (left) and numbers (right). Stroke recognition
 * arrives in Phase 4; for now the writing area ignores the pen.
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

#endif /* PDA_UI_SILK_H */
