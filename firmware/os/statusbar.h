/*
 * statusbar.h — apps' icons for the launcher's title row (pda.h revision 42; statusbar.c).
 *
 * Kept in PDA/apps/.status.txt on the card, a line an icon, tabs between:
 *   app  id  shown(0|1)  side(L|R)  on(0|1)  bits(64 hex digits)  label  text
 * written at each app switch and before turning off, when something changed. The app sets the
 * last four; the user chooses the two in between (launcher's Options > Quick Buttons...).
 */
#ifndef PDA_OS_STATUSBAR_H
#define PDA_OS_STATUSBAR_H

#include <stdbool.h>

#include "os/os.h"
#include "pda.h"

#define SB_MAX     16 /* icons kept, from all apps */
#define SB_PER_APP 4
#define SB_FILE    "/sd/PDA/apps/.status.txt"
#define SB_PERM_FILE "/flash/statusperm.txt"

enum { SB_LEFT = 0, SB_RIGHT = 1 };

typedef struct {
    char app[32]; /* the package's id */
    uint8_t id;   /* the app's number for it, 0-3 */
    bool shown;   /* the user's choice */
    uint8_t side; /* SB_LEFT, SB_RIGHT: the user's choice */
    pda_title_icon_t icon;
} sb_item_t;

int sb_count(void);
const sb_item_t *sb_get(int i);
/* Sets or replaces app's icon `id`, keeping the user's choices (a new one shows, on the right).
 * False if there is no room (SB_MAX) or the id is out of range. */
bool sb_set(const char *app, int id, const pda_title_icon_t *icon);
bool sb_clear(const char *app, int id);
void sb_forget_app(const char *app); /* the app was deleted */
void sb_choose(int i, bool shown, int side);
/* A tap on icon i: its app starts and pda_title_icon_tapped() gives the id. */
void sb_tap(int i);
void sb_save(void);                     /* if something changed */
void sb_app_stopped(const os_app_t *a); /* from os.c */
void sb_reload(void);                   /* tests: read the file again */

/* The user's answer about app `id` (as os/app_perm.h): 1, 0, -1 never asked. */
int sb_perm(const char *id);
void sb_set_perm(const char *id, int allowed);

#endif
