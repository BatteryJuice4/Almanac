/*
 * wordkeys.h — typing words on a phone's number keys, one press a letter (docs/phone.md).
 *
 * os/keypad.c sends the keys as KEY_WORDS... in the order they were pressed; the word they mean
 * most likely (os/words.h: words_by_keys) stands in the field, underlined, until something ends
 * it: a space (0), punctuation (1), an arrow, OK. * puts the next word it could be in its
 * place, Down lists them all, # changes its capitals, Back takes the last key away.
 */
#ifndef PDA_UI_WORDKEYS_H
#define PDA_UI_WORDKEYS_H

#include "ui/form.h"

/* A key for the form: true if it was used up. f's focused field takes words. */
bool ui_wordkeys_key(ui_form_t *f, ui_widget_t *w, uint16_t code);
/* Anything else was pressed: the word stays as it is. */
void ui_wordkeys_end(ui_form_t *f);
/* How many bytes before the cursor of fd are the word still being typed. */
int ui_wordkeys_len(const ui_field_t *fd);

#endif
