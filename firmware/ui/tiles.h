/*
 * tiles.h — a grid of tiles (pda.h revision 67, PDA_CTL_TILES): each a name, a short state and a
 * system icon, drawn dark when on, faint when it can't be used. A tap tells the owner which; a
 * hold (the pen kept down UI_TILES_HOLD_MS) tells it too, as a hold, for a tile's details. Rows
 * that don't fit scroll with a drag. Made for things that are on or off at a glance: lights and
 * switches (the Home Assistant app), favourites, shortcuts.
 *
 * It is a UI_GADGET whose data is the grid's `gadget` (its first member). A tap or hold posts
 * EVT_CTL_SELECT with ctl.id = the widget, ctl.value = the tile, ctl.col = 1 for a hold.
 */
#ifndef UI_TILES_H
#define UI_TILES_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

#define UI_TILES_MAX 64
#define UI_TILE_NAME 24  /* bytes with the 0 */
#define UI_TILE_STATE 16
#define UI_TILES_HOLD_MS 600

enum { UI_TILE_ON = 1, UI_TILE_DIM = 2 };

typedef struct {
    char name[UI_TILE_NAME];
    char state[UI_TILE_STATE];
    int8_t icon; /* a system icon (PDA_ICON_*), -1 none */
    uint8_t flags; /* UI_TILE_ON, UI_TILE_DIM */
} ui_tile_t;

typedef struct {
    ui_gadget_t gadget; /* first: the widget's data points here */
    ui_tile_t *tiles;   /* room for UI_TILES_MAX, the owner's memory */
    int16_t n;
    int8_t cols;
    int16_t top;        /* pixels scrolled */
    /* the pen */
    int16_t down, py, top0; /* the tile under it (-1 none), where it went down */
    bool far, pressed;
    uint64_t down_at;
} ui_tiles_t;

void ui_tiles_init(ui_tiles_t *t, ui_tile_t *tiles, int cols);
int ui_tiles_row_h(void); /* a tile's height */
/* Scrolls just enough to show the tile. */
void ui_tiles_reveal(ui_tiles_t *t, const ui_widget_t *w, int tile);

#endif
