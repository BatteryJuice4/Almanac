/*
 * tokens.h — token fields (pda.h revision 57): a box of short texts ("tokens": people, tags,
 * places) drawn as rounded chips that wrap from line to line, and room after them to type.
 * A tap on the room (or a letter written while a token is chosen) types a new one in a
 * one-line field there; Return, Tab, a comma or a semicolon makes the text a token and goes on
 * typing the next; a tap elsewhere keeps what was typed as one too. Backspace with nothing typed
 * chooses the last token, and again takes it out. A tap on a token chooses it (drawn dark, with
 * an x that takes it out). The same text (case and accents ignored) is never there twice.
 * Choices (the owner's) are suggested while typing, as in a UI_S_FIELD_SUGGEST field.
 *
 * It is a UI_GADGET whose data is the `gadget` (its first member). Its pen up posts
 * EVT_CTL_SELECT with ctl.id = the widget, ctl.value = the part tapped (UI_TOK_ROOM, a token's
 * index, or UI_TOK_X_BASE + index for its x) and ctl.col = 0; the owner then calls
 * ui_tokens_tap(). News (what changed) comes back in an array.
 */
#ifndef UI_TOKENS_H
#define UI_TOKENS_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "ui/form.h"

#define UI_TOK_MAX 32 /* tokens */
#define UI_TOK_LEN 48 /* bytes with the 0 */
#define UI_TOK_ROOM (-1)
#define UI_TOK_X_BASE 1000

enum { UI_TOK_ADDED, UI_TOK_REMOVED, UI_TOK_CHOSEN }; /* what happened */

typedef struct {
    uint8_t what;
    int8_t index;
} ui_tok_news_t;

typedef struct {
    ui_gadget_t gadget;      /* first: the widget's data points here */
    char (*text)[UI_TOK_LEN]; /* room for UI_TOK_MAX, the owner's memory */
    int16_t n;
    int16_t chosen;           /* -1 none */
    int16_t top;              /* the first line shown */
    const char *hint;         /* shown small while it is empty (or NULL) */
    const char *const *choices; /* suggested while typing (the owner's) */
    int16_t nchoices;
    int16_t down;             /* the part under the pen at pen down */
    evt_t owed[2];            /* a tap elsewhere that ended typing: posted after the news */
    bool owing;
} ui_tokens_t;

void ui_tokens_init(ui_tokens_t *t, char (*text)[UI_TOK_LEN]);
/* Adds a token (trimmed; nothing if empty, too many or already there); returns its index or -1. */
int ui_tokens_add(ui_tokens_t *t, const char *s);
void ui_tokens_remove(ui_tokens_t *t, int i);
/* Scrolls so that the room to type (or the chosen token) shows. */
void ui_tokens_show(ui_tokens_t *t, const ui_widget_t *w);

/* A tap on `part` (ctl.value of its EVT_CTL_SELECT), or a character written while the box was
 * tapped last (`ch`; 0 for a tap): chooses, removes, or types, drawing as it goes. Fills news
 * (room for UI_TOK_MAX + 2) and returns how many. */
int ui_tokens_tap(ui_form_t *f, ui_widget_t *w, ui_tokens_t *t, int part, ui_tok_news_t *news);
int ui_tokens_char(ui_form_t *f, ui_widget_t *w, ui_tokens_t *t, uint32_t ch,
                   ui_tok_news_t *news);
/* After posting the news: the tap elsewhere that ended the typing (pen down and up), if any. */
void ui_tokens_post_owed(ui_tokens_t *t);

#endif
