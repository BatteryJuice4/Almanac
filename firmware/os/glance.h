/*
 * glance.h — glance cards: card apps' short summaries for Today and the launcher (pda.h
 * revision 51; glance.c).
 *
 * Each app has at most one card, up to two lines of text it sets with pda_glance_set, kept in
 * PDA/apps/.glance.txt on the card, a line a card, tabs between:
 *   app  changed(seconds since 1970, local)  text (a line break written as \n, \ as \\)
 * The user's switch, Settings > Glance cards ("glance.on"), is off by default (user,
 * 2026-12-16: some people find such cards more overstimulating than useful). While it is off
 * apps still set their cards, but the launcher shows none and pda_glances answers
 * PDA_E_DENIED, so Today shows none either.
 */
#ifndef PDA_OS_GLANCE_H
#define PDA_OS_GLANCE_H

#include <stdbool.h>
#include <stdint.h>

#include "pda.h"

#define GLANCE_MAX  32 /* cards kept, from all apps */
#define GLANCE_FILE "/sd/PDA/apps/.glance.txt"
#define GLANCE_KEY  "glance.on"

bool glance_on(void); /* the user's switch */
void glance_set_on(bool on);

/* The cards of installed apps, the most recently changed first. */
int glance_count(void);
bool glance_get(int i, pda_glance_t *out);
void glance_tap(int i); /* opens the card's app */

bool glance_set(const char *app, const char *text, int64_t now); /* "" or NULL clears */
void glance_forget_app(const char *app); /* the app was deleted */
void glance_reload(void);                 /* tests: read the file again */

#endif
