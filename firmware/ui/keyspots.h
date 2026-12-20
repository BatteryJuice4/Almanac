/*
 * keyspots.h — the places an app draws itself and the pen can tap, for a phone's keys (pda.h
 * revision 65: pda_key_spots; docs/phone.md). The arrows move a frame from one to the next and on
 * to the form's controls; OK is the pen on the frame's middle, down and up with the key
 * (os/keypad.c). The frame is put over the picture as it is sent to the screen (ui/fb.c), so the
 * app draws as it likes under it. One set at a time: the app's form's.
 */
#ifndef UI_KEYSPOTS_H
#define UI_KEYSPOTS_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

#define UI_SPOTS_MAX 64

typedef struct { /* the same as pda_key_spot_t */
    int16_t x, y, w, h;  /* on the screen; a grid's whole rectangle */
    uint16_t cols, rows; /* a grid of places; 0 or 1: one */
    uint16_t flags;      /* UI_SPOT_*: past this side, the arrow is the app's */
} ui_spot_t;
enum { UI_SPOT_UP = 1, UI_SPOT_DOWN = 2, UI_SPOT_LEFT = 4, UI_SPOT_RIGHT = 8, UI_SPOT_ALL = 15 };

/* f's places (copied); n 0: none. The frame stays on the place with the same number. */
void ui_spots_set(ui_form_t *f, const ui_spot_t *s, int n);
/* The form's controls went: its places too. The next ones start with the frame where it was. */
void ui_spots_clear(void);
void ui_spots_reset(void); /* another app */

int ui_spots_at(int *cell);           /* the frame's place, or -1: on a control, or nowhere */
bool ui_spots_go(int at, int cell);   /* puts it there; false if there is no such place */
bool ui_spots_on(const ui_form_t *f); /* the keys are on one of f's places */
void ui_spots_off(void);              /* they went to a control */
bool ui_spots_all(void);              /* its place keeps all four arrows: a map */

/* How far b is from a that way, -1: it is not that way (ui/form.c's). */
typedef int (*ui_spot_way_t)(ui_rect_t a, ui_rect_t b, int key);
typedef enum { UI_SPOT_NOT = 0, UI_SPOT_MOVED, UI_SPOT_APPS } ui_spot_move_t;
ui_spot_move_t ui_spots_step(int key); /* inside its grid, or past a side that is the app's */
/* The nearest place that way from `from`, nearer than `near` (-1: any): goes there. */
bool ui_spots_enter(const ui_form_t *f, ui_rect_t from, int key, int near, ui_spot_way_t way);
ui_rect_t ui_spots_rect(void);

bool ui_spots_tap(int *x, int *y); /* where OK puts the pen; false: OK is the form's */
bool ui_spots_news(int *at, int *cell); /* the keys moved it (at -1: to a control) */

/* For ui/fb.c, around sending the picture. */
void ui_spots_refresh(void); /* marks the rows the frame left or reached */
void ui_spots_draw(bool on); /* over the picture, then what was under it back */

#endif /* UI_KEYSPOTS_H */
