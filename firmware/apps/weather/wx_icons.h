/*
 * wx_icons.h — weather pictures for each condition (os/wx.h), drawn at any size (Weather
 * uses 44 for now and 16 in the days list).
 */
#ifndef PDA_APPS_WX_ICONS_H
#define PDA_APPS_WX_ICONS_H

#include <stdbool.h>

#include "os/wx.h"

/* Draws c in the square at x, y of side `size`; night: a moon instead of the sun; sel:
 * on a selected (inverted) row. */
void wx_icon_draw(wx_cond_t c, bool night, int x, int y, int size, bool sel);

#endif
