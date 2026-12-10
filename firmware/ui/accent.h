/*
 * accent.h — adding accents to letters (docs/unicode.md, stage 1c): the accent strokes,
 * a keyboard's dead keys and the on-screen keyboard's hold menu all use these, so they
 * offer the same letters: the ones the fonts draw.
 */
#ifndef PDA_UI_ACCENT_H
#define PDA_UI_ACCENT_H

#include <stdint.h>

typedef enum {
    UI_ACC_ACUTE = 1, /* é */
    UI_ACC_GRAVE,     /* è */
    UI_ACC_CIRCUMFLEX, /* ê */
    UI_ACC_TILDE,     /* ñ */
    UI_ACC_DIAERESIS, /* ë */
    UI_ACC_CARON,     /* č */
    UI_ACC_RING,      /* å */
} ui_accent_t;

/* letter with the accent (the case kept: 'E' -> 'É'), or 0 if there is no such letter the
 * fonts draw. */
uint32_t ui_accent_add(uint32_t letter, ui_accent_t accent);

/* The other forms of letter a-z (any case: the forms follow it), the ones the fonts draw,
 * in code order, then letters without a mark that belong with it (a: æ). Returns how
 * many, at most cap. */
int ui_accent_forms(uint32_t letter, uint16_t *out, int cap);

#endif /* PDA_UI_ACCENT_H */
