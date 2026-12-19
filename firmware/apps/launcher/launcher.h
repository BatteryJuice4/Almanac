#ifndef PDA_APP_LAUNCHER_H
#define PDA_APP_LAUNCHER_H

#include "os/os.h"
#include "ui/draw.h"

/* The home screen: an icon grid of every app that is not OS_APP_HIDDEN. */
extern const os_app_t launcher_app;

/* Formats a wall-clock time as "h:mm am" (no leading zero). */
void launcher_format_time(int64_t secs, char *out, int size);

/* Orders of the grid (Options > Sort Apps; saved as the setting "launch.sort"). */
enum {
    LAUNCHER_SORT_AZ,       /* by name (the default) */
    LAUNCHER_SORT_ZA,
    LAUNCHER_SORT_NEWEST,   /* first listed on this card; built-in apps count as oldest */
    LAUNCHER_SORT_OLDEST,
    LAUNCHER_SORT_LARGEST,  /* the app's files; built-in apps count as smallest */
    LAUNCHER_SORT_SMALLEST,
    LAUNCHER_SORT_CATEGORY, /* every app, under category headings, by name in each */
    LAUNCHER_SORT_COUNT
};
#define LAUNCHER_ALL (-2) /* the category popup's "All" (LDB_UNFILED is Unfiled) */
#define LAUNCHER_FAVORITES (-3)
#define LAUNCHER_RECENT    (-4) /* os/recent.h */

/* App menu dialogs (launcher_pkg.c). True if the installed apps changed. */
bool launcher_delete_app(void);
/* The menu of an icon held in the grid: Info, Add to Favorites, Category..., Settings... (if it has a page),
 * Delete... (card apps), and the app's Stop item while its background work runs
 * (os_app_t.bg_label). True if the grid must be made again (deleted, recategorised). */
bool launcher_app_options(const os_app_t *app);

/* Category and sort dialogs (launcher_cat.c). Memory from the app heap, released after. */
/* The order chosen, or -1 (Cancel). */
int launcher_choose_sort(int current);
/* Edit Categories: new, rename, delete. *shown (a category, LAUNCHER_ALL or LDB_UNFILED)
 * follows a rename or delete of the category being shown. Saves the changes. */
void launcher_edit_categories(int *shown);
/* The Category dialog: puts apps (`n`, by name) in categories. Saves the changes. */
void launcher_assign_categories(const os_app_t **apps, int n);

/* The quick buttons in the title row (launcher_panel.c). Those that fit in w pixels, of what the
 * device has and the user chose: returns the width they take (0: none); call it before
 * drawing. Then drawing them in r with one pressed (-1: none), and the one at a point. */
int launcher_panel_fit(int w);
void launcher_panel_draw(ui_rect_t r, int pressed);
int launcher_panel_at(ui_rect_t r, int x, int y);
/* A button tapped, or held (its menu). Returns a line to show for a moment, or NULL. */
const char *launcher_panel_tap(int i);
const char *launcher_panel_hold(int i);
/* Options > Quick Buttons...: which buttons there are, and apps' icons and their sides. */
void launcher_panel_choose(void);

/* The battery in the title row, as chosen in Settings > Power ("launch.batt"). */
enum { BATT_BOTH = 0, BATT_ICON = 1, BATT_PERCENT = 2, BATT_HIDDEN = 3 };
int launcher_battery_style(void);
/* The built-in apps' title-row icons brought up to date (launcher_sysicons.c); full also reads
 * Mail's unread count from the card. True if the row's look changed. */
bool launcher_sys_icons(bool full);
/* The same for a phone's status line (ui/phonebar.h); news: something came in. */
void launcher_phone_icons(bool news);
void launcher_set_battery_style(int style);

/* An app's name in the launcher (its title). */
const char *launcher_app_title(const os_app_t *app);
/* A category's name as shown: the standard ones (pda.h) in the user's language, the user's own
 * as they are. Files and settings keep launcher_db_cat_name(). */
const char *launcher_cat_shown(int cat);
/* Order for lists: letters, then accents, then case (ui_str_collate). */
int launcher_strcmp_ci(const char *a, const char *b);

#endif
