#ifndef PDA_APP_LAUNCHER_H
#define PDA_APP_LAUNCHER_H

#include "os/os.h"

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

/* App menu dialogs (launcher_pkg.c). True if the installed apps changed. */
bool launcher_delete_app(void);
/* The menu of an icon held in the grid: Info, Category..., Settings... (if it has a page),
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

/* An app's name in the launcher (its title). */
const char *launcher_app_title(const os_app_t *app);
/* Order for lists: letters, then accents, then case (ui_str_collate). */
int launcher_strcmp_ci(const char *a, const char *b);

#endif
